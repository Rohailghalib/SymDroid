/* hostedbridge.c: the Android end of the host bridge (docs/hosted-eka2/host-bridge.md).
 * The hosted board connects to HOST_BRIDGE_SOCKET (SOCK_SEQPACKET). This daemon answers
 * echo, clock, net and camera. Camera frames come from HostCamera.kt (Camera2), never a test pattern.
 * Packet data for the stock firmware still uses the fake modem (HOST_NET_TUN); the `net` service
 * is the documented host-bridge path for hbbca.
 * Original work for qembian. */
#define _GNU_SOURCE
#include <jni.h>
#include <android/log.h>
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#define LOG(...) __android_log_print(ANDROID_LOG_INFO, "qembian-hosted", __VA_ARGS__)

enum { HB_VERSION = 1, HB_HDR = 24, HB_MAX_PAYLOAD = 8192, HB_MAX_MSG = 24 + 8192 };
enum { HB_OPEN = 1, HB_CLOSE = 2, HB_REQUEST = 3, HB_REPLY = 4, HB_CANCEL = 5, HB_NOTIFY = 6 };
enum { KErrNone = 0, KErrNotFound = -1, KErrCancel = -3, KErrNotSupported = -5, KErrArgument = -6,
       KErrInUse = -14, KErrNotReady = -18, KErrTooBig = -40, KErrGeneral = -2,
       KErrHardwareNotAvailable = -44 };
enum { MAX_CH = 32, FRAME_HDR = 16, CHUNK = HB_MAX_PAYLOAD - FRAME_HDR, NET_Q = 64 };
enum { OP_INFO = 1, OP_RESERVE = 2, OP_RELEASE = 3, OP_VF_START = 4, OP_VF_STOP = 5,
       OP_VF_FRAME = 6, OP_CAPTURE = 7, OP_CAPTURE_READ = 8, OP_SET = 9 };

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static void wr16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

struct channel {
	int used;
	uint32_t num;
	char name[33];
	int cam_index;
	int vf;
	int waiting;
	uint32_t wait_id, wait_after;
	uint8_t *frame;
	uint32_t framelen, frameseq;
	uint8_t *still;
	uint32_t stilllen;
	int net_open;
	int recv_pending;
	uint32_t recv_id, recv_op;
	uint8_t q[NET_Q][1500];
	uint16_t qlen[NET_Q];
	int qh, qt, qn;
};

static struct {
	int listen, conn, run;
	pthread_t th;
	pthread_mutex_t lock;
	char path[108];
	char zone[65];
	int32_t tz_off, dst;
	struct channel ch[MAX_CH];
	JavaVM *vm;
	jclass camcls;
	int owner[8];
} B;

static JNIEnv *jenv(void)
{
	JNIEnv *env = NULL;
	if (!B.vm) return NULL;
	if ((*B.vm)->GetEnv(B.vm, (void **)&env, JNI_VERSION_1_6) == JNI_OK) return env;
	if ((*B.vm)->AttachCurrentThread(B.vm, &env, NULL) == 0) return env;
	return NULL;
}

static void send_msg(uint16_t type, uint32_t ch, uint32_t id, uint32_t op, int32_t st, const uint8_t *pl, uint32_t n)
{
	uint8_t buf[HB_MAX_MSG];
	if (B.conn < 0 || n > HB_MAX_PAYLOAD) return;
	wr16(buf, HB_VERSION); wr16(buf + 2, type); wr32(buf + 4, ch); wr32(buf + 8, id);
	wr32(buf + 12, op); wr32(buf + 16, (uint32_t)st); wr32(buf + 20, n);
	if (n && pl) memcpy(buf + HB_HDR, pl, n);
	send(B.conn, buf, HB_HDR + n, MSG_NOSIGNAL);
}

static struct channel *ch_find(uint32_t num)
{
	for (int i = 0; i < MAX_CH; i++)
		if (B.ch[i].used && B.ch[i].num == num) return &B.ch[i];
	return NULL;
}

static void cam_free(struct channel *c)
{
	free(c->frame); c->frame = NULL; c->framelen = 0;
	free(c->still); c->still = NULL; c->stilllen = 0;
	c->waiting = 0; c->vf = 0;
	if (c->cam_index >= 0 && c->cam_index < 8 && B.owner[c->cam_index] == (int)c->num)
		B.owner[c->cam_index] = 0;
	c->cam_index = -1;
}

static struct channel *ch_alloc(uint32_t num, const char *name)
{
	for (int i = 0; i < MAX_CH; i++) if (!B.ch[i].used) {
		memset(&B.ch[i], 0, sizeof B.ch[i]);
		B.ch[i].used = 1; B.ch[i].num = num; B.ch[i].cam_index = -1;
		strncpy(B.ch[i].name, name, 32);
		return &B.ch[i];
	}
	return NULL;
}

static uint32_t clock_payload(uint8_t *out)
{
	struct timespec rt, mt;
	clock_gettime(CLOCK_REALTIME, &rt);
	clock_gettime(CLOCK_MONOTONIC, &mt);
	uint64_t rns = (uint64_t)rt.tv_sec * 1000000000ull + (uint64_t)rt.tv_nsec;
	uint64_t mns = (uint64_t)mt.tv_sec * 1000000000ull + (uint64_t)mt.tv_nsec;
	uint8_t nlen = (uint8_t)strlen(B.zone);
	memcpy(out, &rns, 8); memcpy(out + 8, &mns, 8);
	wr32(out + 16, (uint32_t)B.tz_off);
	wr32(out + 20, (uint32_t)B.dst);
	wr32(out + 24, 1u | (nlen ? 2u : 0u));
	out[28] = nlen;
	memcpy(out + 29, B.zone, nlen);
	return 29 + nlen;
}

static uint16_t ip_csum(const uint8_t *p, int n)
{
	uint32_t acc = 0;
	while (n > 1) { acc += ((uint32_t)p[0] << 8) | p[1]; p += 2; n -= 2; }
	if (n) acc += (uint32_t)p[0] << 8;
	while (acc >> 16) acc = (acc & 0xffff) + (acc >> 16);
	return (uint16_t)~acc;
}

static void net_enqueue(struct channel *c, const uint8_t *pkt, int n)
{
	if (n <= 0 || n > 1500) return;
	if (c->qn == NET_Q) { c->qh = (c->qh + 1) % NET_Q; c->qn--; }
	memcpy(c->q[c->qt], pkt, (size_t)n);
	c->qlen[c->qt] = (uint16_t)n;
	c->qt = (c->qt + 1) % NET_Q;
	c->qn++;
}

static void net_flush_recv(struct channel *c)
{
	if (!c->recv_pending || c->qn == 0) return;
	uint8_t out[HB_MAX_PAYLOAD];
	int o = 2, count = 0;
	while (c->qn && o + 2 + c->qlen[c->qh] <= HB_MAX_PAYLOAD) {
		wr16(out + o, c->qlen[c->qh]);
		memcpy(out + o + 2, c->q[c->qh], c->qlen[c->qh]);
		o += 2 + c->qlen[c->qh];
		c->qh = (c->qh + 1) % NET_Q;
		c->qn--;
		count++;
	}
	wr16(out, (uint16_t)count);
	send_msg(HB_REPLY, c->num, c->recv_id, c->recv_op, KErrNone, out, (uint32_t)o);
	c->recv_pending = 0;
}

static void net_tx(struct channel *c, const uint8_t *pkt, int n)
{
	if (n < 20 || (pkt[0] >> 4) != 4) return;
	int ihl = (pkt[0] & 15) * 4;
	int tot = (pkt[2] << 8) | pkt[3];
	if (ihl < 20 || tot > n || tot < ihl) return;
	if (pkt[9] == 1 && tot >= ihl + 8 && pkt[ihl] == 8) {	/* ICMP echo: answer as the destination */
		uint8_t r[1500];
		memcpy(r, pkt, (size_t)tot);
		memcpy(r + 12, pkt + 16, 4);
		memcpy(r + 16, pkt + 12, 4);
		r[ihl] = 0; r[ihl + 2] = r[ihl + 3] = 0;
		uint16_t ic = ip_csum(r + ihl, tot - ihl);
		r[ihl + 2] = (uint8_t)(ic >> 8); r[ihl + 3] = (uint8_t)ic;
		r[10] = r[11] = 0;
		uint16_t ip = ip_csum(r, ihl);
		r[10] = (uint8_t)(ip >> 8); r[11] = (uint8_t)ip;
		net_enqueue(c, r, tot);
		net_flush_recv(c);
		return;
	}
	if (pkt[9] == 17 && tot >= ihl + 8) {	/* UDP: forward and wait briefly for a reply */
		int fd = socket(AF_INET, SOCK_DGRAM, 0);
		if (fd < 0) return;
		struct timeval tv = { .tv_sec = 2, .tv_usec = 0 };
		setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
		struct sockaddr_in sa;
		memset(&sa, 0, sizeof sa);
		sa.sin_family = AF_INET;
		sa.sin_port = htons((uint16_t)((pkt[ihl + 2] << 8) | pkt[ihl + 3]));
		uint32_t dip = ((uint32_t)pkt[16] << 24) | ((uint32_t)pkt[17] << 16) | ((uint32_t)pkt[18] << 8) | pkt[19];
		if (dip == 0x0a000203) dip = 0x08080808;
		if (dip == 0x0a000202) dip = 0x7f000001;
		sa.sin_addr.s_addr = htonl(dip);
		sendto(fd, pkt + ihl + 8, (size_t)(tot - ihl - 8), 0, (struct sockaddr *)&sa, sizeof sa);
		uint8_t data[1400];
		int rn = (int)recv(fd, data, sizeof data, 0);
		close(fd);
		if (rn <= 0) return;
		uint8_t r[1500];
		int l4 = 8 + rn, rtot = 20 + l4;
		memset(r, 0, 20);
		r[0] = 0x45; r[2] = (uint8_t)(rtot >> 8); r[3] = (uint8_t)rtot; r[8] = 64; r[9] = 17;
		memcpy(r + 12, pkt + 16, 4); memcpy(r + 16, pkt + 12, 4);
		uint16_t ip = ip_csum(r, 20); r[10] = (uint8_t)(ip >> 8); r[11] = (uint8_t)ip;
		r[20] = pkt[ihl + 2]; r[21] = pkt[ihl + 3];
		r[22] = pkt[ihl]; r[23] = pkt[ihl + 1];
		r[24] = (uint8_t)(l4 >> 8); r[25] = (uint8_t)l4;
		memcpy(r + 28, data, (size_t)rn);
		net_enqueue(c, r, rtot);
		net_flush_recv(c);
	}
}

static jbyteArray call_bytes(JNIEnv *env, const char *name, const char *sig, ...)
{
	jmethodID m = (*env)->GetStaticMethodID(env, B.camcls, name, sig);
	if (!m) return NULL;
	va_list ap; va_start(ap, sig);
	jbyteArray a = (jbyteArray)(*env)->CallStaticObjectMethodV(env, B.camcls, m, ap);
	va_end(ap);
	if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); return NULL; }
	return a;
}

static int call_int(JNIEnv *env, const char *name, const char *sig, ...)
{
	jmethodID m = (*env)->GetStaticMethodID(env, B.camcls, name, sig);
	if (!m) return KErrGeneral;
	va_list ap; va_start(ap, sig);
	jint r = (*env)->CallStaticIntMethodV(env, B.camcls, m, ap);
	va_end(ap);
	if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); return KErrGeneral; }
	return (int)r;
}

static void copy_jbytes(JNIEnv *env, jbyteArray a, uint8_t **dst, uint32_t *n)
{
	free(*dst); *dst = NULL; *n = 0;
	if (!a) return;
	jsize len = (*env)->GetArrayLength(env, a);
	if (len <= 0) return;
	*dst = malloc((size_t)len);
	if (!*dst) return;
	(*env)->GetByteArrayRegion(env, a, 0, len, (jbyte *)*dst);
	*n = (uint32_t)len;
}

static void cam_chunk(struct channel *c, uint32_t offset, uint8_t *out, uint32_t *n)
{
	uint32_t left = c->framelen > offset ? c->framelen - offset : 0;
	if (left > CHUNK) left = CHUNK;
	wr32(out, c->frameseq); wr32(out + 4, c->framelen); wr32(out + 8, offset); wr32(out + 12, 0);
	if (left) memcpy(out + FRAME_HDR, c->frame + offset, left);
	*n = FRAME_HDR + left;
}

static int cam_take_frame(struct channel *c, JNIEnv *env)
{
	jmethodID ms = (*env)->GetStaticMethodID(env, B.camcls, "frameSeq", "()I");
	jmethodID mb = (*env)->GetStaticMethodID(env, B.camcls, "frameBytes", "()[B");
	if (!ms || !mb) return 0;
	int seq = (*env)->CallStaticIntMethod(env, B.camcls, ms);
	jbyteArray a = (jbyteArray)(*env)->CallStaticObjectMethod(env, B.camcls, mb);
	if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); return 0; }
	if (!a) return 0;
	copy_jbytes(env, a, &c->frame, &c->framelen);
	(*env)->DeleteLocalRef(env, a);
	c->frameseq = (uint32_t)seq;
	return c->frame != NULL;
}

static void cam_try_wait(struct channel *c)
{
	if (!c->waiting || !c->vf) return;
	JNIEnv *env = jenv();
	if (!env || !B.camcls) return;
	jmethodID ms = (*env)->GetStaticMethodID(env, B.camcls, "frameSeq", "()I");
	int seq = ms ? (*env)->CallStaticIntMethod(env, B.camcls, ms) : 0;
	if ((uint32_t)seq > c->wait_after && cam_take_frame(c, env)) {
		uint8_t out[HB_MAX_PAYLOAD];
		uint32_t n = 0;
		cam_chunk(c, 0, out, &n);
		send_msg(HB_REPLY, c->num, c->wait_id, OP_VF_FRAME, KErrNone, out, n);
		c->waiting = 0;
	}
}

static void handle_camera(struct channel *c, uint32_t id, uint32_t op, const uint8_t *pl, uint32_t n)
{
	JNIEnv *env = jenv();
	if (!env || !B.camcls) { send_msg(HB_REPLY, c->num, id, op, KErrNotReady, NULL, 0); return; }
	if (op == OP_INFO) {
		if (n < 4) { send_msg(HB_REPLY, c->num, id, op, KErrArgument, NULL, 0); return; }
		int index = (int)rd32(pl);
		jbyteArray a = call_bytes(env, "infoBytes", "(I)[B", index);
		uint8_t *buf = NULL; uint32_t ln = 0;
		copy_jbytes(env, a, &buf, &ln);
		if (a) (*env)->DeleteLocalRef(env, a);
		int count = call_int(env, "cameraCount", "()I");
		int st = (index < 0 || index >= count) ? KErrNotFound : KErrNone;
		send_msg(HB_REPLY, c->num, id, op, st, buf, ln);
		free(buf);
		return;
	}
	if (op == OP_RESERVE) {
		if (n < 4) { send_msg(HB_REPLY, c->num, id, op, KErrArgument, NULL, 0); return; }
		int index = (int)rd32(pl);
		int count = call_int(env, "cameraCount", "()I");
		if (index < 0 || index >= count) { send_msg(HB_REPLY, c->num, id, op, KErrNotFound, NULL, 0); return; }
		if (index < 8 && B.owner[index] && B.owner[index] != (int)c->num) {
			send_msg(HB_REPLY, c->num, id, op, KErrInUse, NULL, 0); return;
		}
		int r = call_int(env, "reserveCam", "(I)I", index);
		if (r != 0) { send_msg(HB_REPLY, c->num, id, op, r < 0 ? r : KErrHardwareNotAvailable, NULL, 0); return; }
		c->cam_index = index;
		if (index < 8) B.owner[index] = (int)c->num;
		LOG("HBCAM: reserved %d", index);
		send_msg(HB_REPLY, c->num, id, op, KErrNone, NULL, 0);
		return;
	}
	if (op == OP_RELEASE) {
		jmethodID m = (*env)->GetStaticMethodID(env, B.camcls, "releaseCam", "()V");
		if (m) (*env)->CallStaticVoidMethod(env, B.camcls, m);
		cam_free(c);
		send_msg(HB_REPLY, c->num, id, op, KErrNone, NULL, 0);
		return;
	}
	if (op == OP_VF_START) {
		if (n < 16) { send_msg(HB_REPLY, c->num, id, op, KErrArgument, NULL, 0); return; }
		if (c->cam_index < 0) { send_msg(HB_REPLY, c->num, id, op, KErrNotReady, NULL, 0); return; }
		uint32_t w = rd32(pl), h = rd32(pl + 4), fmt = rd32(pl + 8);
		int r = call_int(env, "startViewfinder", "(III)I", (jint)w, (jint)h, (jint)fmt);
		if (r != 0) { send_msg(HB_REPLY, c->num, id, op, r < 0 ? r : KErrHardwareNotAvailable, NULL, 0); return; }
		c->vf = 1; c->waiting = 0;
		free(c->frame); c->frame = NULL; c->framelen = 0;
		uint8_t out[16];
		wr32(out, w); wr32(out + 4, h); wr32(out + 8, w * (fmt == 1 ? 4 : 2)); wr32(out + 12, fmt);
		LOG("HBCAM: viewfinder %ux%u fmt %u", w, h, fmt);
		send_msg(HB_REPLY, c->num, id, op, KErrNone, out, 16);
		return;
	}
	if (op == OP_VF_STOP) {
		jmethodID m = (*env)->GetStaticMethodID(env, B.camcls, "stopViewfinder", "()V");
		if (m) (*env)->CallStaticVoidMethod(env, B.camcls, m);
		if (c->waiting) send_msg(HB_REPLY, c->num, c->wait_id, OP_VF_FRAME, KErrCancel, NULL, 0);
		c->waiting = 0; c->vf = 0;
		free(c->frame); c->frame = NULL; c->framelen = 0;
		send_msg(HB_REPLY, c->num, id, op, KErrNone, NULL, 0);
		return;
	}
	if (op == OP_VF_FRAME) {
		if (n < 8) { send_msg(HB_REPLY, c->num, id, op, KErrArgument, NULL, 0); return; }
		if (!c->vf) { send_msg(HB_REPLY, c->num, id, op, KErrNotReady, NULL, 0); return; }
		uint32_t after = rd32(pl), offset = rd32(pl + 4);
		if (offset) {
			if (!c->frame || offset >= c->framelen) {
				send_msg(HB_REPLY, c->num, id, op, c->frame ? KErrArgument : KErrNotReady, NULL, 0);
				return;
			}
			uint8_t out[HB_MAX_PAYLOAD];
			uint32_t ln = 0;
			cam_chunk(c, offset, out, &ln);
			send_msg(HB_REPLY, c->num, id, op, KErrNone, out, ln);
			return;
		}
		if (c->waiting) send_msg(HB_REPLY, c->num, c->wait_id, OP_VF_FRAME, KErrCancel, NULL, 0);
		c->waiting = 1; c->wait_id = id; c->wait_after = after;
		cam_try_wait(c);
		return;
	}
	if (op == OP_CAPTURE) {
		if (n < 16) { send_msg(HB_REPLY, c->num, id, op, KErrArgument, NULL, 0); return; }
		if (c->cam_index < 0) { send_msg(HB_REPLY, c->num, id, op, KErrNotReady, NULL, 0); return; }
		uint32_t w = rd32(pl), h = rd32(pl + 4), fmt = rd32(pl + 8), q = rd32(pl + 12);
		int r = call_int(env, "captureStill", "(IIII)I", (jint)w, (jint)h, (jint)fmt, (jint)q);
		if (r != 0) { send_msg(HB_REPLY, c->num, id, op, r < 0 ? r : KErrNotReady, NULL, 0); return; }
		jbyteArray a = call_bytes(env, "stillJpegBytes", "()[B");
		copy_jbytes(env, a, &c->still, &c->stilllen);
		if (a) (*env)->DeleteLocalRef(env, a);
		if (!c->still) { send_msg(HB_REPLY, c->num, id, op, KErrNotReady, NULL, 0); return; }
		uint8_t out[12];
		wr32(out, c->stilllen); wr32(out + 4, w); wr32(out + 8, h);
		LOG("HBCAM: still %ux%u %u bytes", w, h, c->stilllen);
		send_msg(HB_REPLY, c->num, id, op, KErrNone, out, 12);
		return;
	}
	if (op == OP_CAPTURE_READ) {
		if (n < 4) { send_msg(HB_REPLY, c->num, id, op, KErrArgument, NULL, 0); return; }
		if (!c->still) { send_msg(HB_REPLY, c->num, id, op, KErrNotReady, NULL, 0); return; }
		uint32_t off = rd32(pl);
		uint32_t left = c->stilllen > off ? c->stilllen - off : 0;
		if (left > HB_MAX_PAYLOAD) left = HB_MAX_PAYLOAD;
		send_msg(HB_REPLY, c->num, id, op, KErrNone, c->still + off, left);
		return;
	}
	if (op == OP_SET) {
		if (n < 8) { send_msg(HB_REPLY, c->num, id, op, KErrArgument, NULL, 0); return; }
		send_msg(HB_REPLY, c->num, id, op, KErrNone, NULL, 0);
		return;
	}
	send_msg(HB_REPLY, c->num, id, op, KErrNotSupported, NULL, 0);
}

static void handle_request(struct channel *c, uint32_t id, uint32_t op, const uint8_t *pl, uint32_t n)
{
	if (!strcmp(c->name, "echo")) {
		if (op == 1) { send_msg(HB_REPLY, c->num, id, op, KErrNone, pl, n); return; }
		send_msg(HB_REPLY, c->num, id, op, KErrNotSupported, NULL, 0);
		return;
	}
	if (!strcmp(c->name, "clock")) {
		uint8_t t[96];
		if (op == 1) { uint32_t ln = clock_payload(t); send_msg(HB_REPLY, c->num, id, op, KErrNone, t, ln); return; }
		if (op == 2) {
			send_msg(HB_REPLY, c->num, id, op, KErrNone, NULL, 0);
			uint32_t ln = clock_payload(t);
			send_msg(HB_NOTIFY, c->num, 0, 1, 0, t, ln);
			return;
		}
		if (op == 3) { send_msg(HB_REPLY, c->num, id, op, KErrNone, NULL, 0); return; }
		send_msg(HB_REPLY, c->num, id, op, KErrNotSupported, NULL, 0);
		return;
	}
	if (!strcmp(c->name, "camera")) {
		handle_camera(c, id, op, pl, n);
		return;
	}
	if (!strcmp(c->name, "net")) {
		if (op == 1) {
			c->net_open = 1; c->qh = c->qt = c->qn = 0; c->recv_pending = 0;
			uint8_t mtu[2] = { 0xdc, 0x05 };	/* 1500 LE */
			send_msg(HB_REPLY, c->num, id, op, KErrNone, mtu, 2);
			return;
		}
		if (!c->net_open) { send_msg(HB_REPLY, c->num, id, op, KErrNotReady, NULL, 0); return; }
		if (op == 2) { net_tx(c, pl, (int)n); send_msg(HB_REPLY, c->num, id, op, KErrNone, NULL, 0); return; }
		if (op == 3) { c->net_open = 0; send_msg(HB_REPLY, c->num, id, op, KErrNone, NULL, 0); return; }
		if (op == 4) {
			uint8_t cfg[20];
			memset(cfg, 0, sizeof cfg);
			cfg[0] = 10; cfg[1] = 0; cfg[2] = 2; cfg[3] = 15;
			cfg[4] = 10; cfg[5] = 0; cfg[6] = 2; cfg[7] = 3;
			cfg[12] = 0xdc; cfg[13] = 0x05;
			send_msg(HB_REPLY, c->num, id, op, KErrNone, cfg, 20);
			return;
		}
		if (op == 5) {
			if (c->recv_pending) { send_msg(HB_REPLY, c->num, id, op, KErrInUse, NULL, 0); return; }
			c->recv_pending = 1; c->recv_id = id; c->recv_op = op;
			net_flush_recv(c);
			return;
		}
		send_msg(HB_REPLY, c->num, id, op, KErrNotSupported, NULL, 0);
		return;
	}
	send_msg(HB_REPLY, c->num, id, op, KErrNotFound, NULL, 0);
}

static void handle_packet(const uint8_t *pkt, int len)
{
	if (len < HB_HDR) return;
	uint16_t ver = rd16(pkt), type = rd16(pkt + 2);
	uint32_t ch = rd32(pkt + 4), id = rd32(pkt + 8), op = rd32(pkt + 12);
	uint32_t n = rd32(pkt + 20);
	if (ver != HB_VERSION) {
		if (type == HB_OPEN || type == HB_REQUEST) send_msg(HB_REPLY, ch, id, op, KErrNotSupported, NULL, 0);
		return;
	}
	if (n > HB_MAX_PAYLOAD || (int)(HB_HDR + n) != len) return;
	const uint8_t *pl = pkt + HB_HDR;
	if (type == HB_OPEN) {
		if (n < 1 || n > 32) { send_msg(HB_REPLY, ch, id, op, KErrArgument, NULL, 0); return; }
		char name[33];
		memcpy(name, pl, n); name[n] = 0;
		if (strcmp(name, "echo") && strcmp(name, "clock") && strcmp(name, "net") && strcmp(name, "camera")) {
			send_msg(HB_REPLY, ch, id, op, KErrNotFound, NULL, 0);
			return;
		}
		if (!ch_alloc(ch, name)) { send_msg(HB_REPLY, ch, id, op, KErrNotReady, NULL, 0); return; }
		send_msg(HB_REPLY, ch, id, op, KErrNone, NULL, 0);
		LOG("HBRIDGE: open %s ch %u", name, ch);
		return;
	}
	struct channel *c = ch_find(ch);
	if (type == HB_CLOSE) { if (c) { cam_free(c); memset(c, 0, sizeof *c); } return; }
	if (type == HB_CANCEL) {
		if (c && c->waiting && c->wait_id == id) c->waiting = 0;
		return;
	}
	if (type == HB_REQUEST) {
		if (!c) { send_msg(HB_REPLY, ch, id, op, KErrNotReady, NULL, 0); return; }
		handle_request(c, id, op, pl, n);
	}
}

static void drop_conn(void)
{
	if (B.conn >= 0) { close(B.conn); B.conn = -1; }
	for (int i = 0; i < MAX_CH; i++) if (B.ch[i].used) cam_free(&B.ch[i]);
	memset(B.ch, 0, sizeof B.ch);
	memset(B.owner, 0, sizeof B.owner);
}

static void *bridge_thread(void *arg)
{
	(void)arg;
	LOG("HBRIDGE: listening on %s", B.path);
	while (B.run) {
		struct pollfd p[2];
		int np = 0;
		p[np++] = (struct pollfd){ B.listen, POLLIN, 0 };
		if (B.conn >= 0) p[np++] = (struct pollfd){ B.conn, POLLIN, 0 };
		int r = poll(p, (nfds_t)np, 50);
		if (!B.run) break;
		if (r > 0 && (p[0].revents & POLLIN)) {
			int fd = accept(B.listen, NULL, NULL);
			if (fd >= 0) {
				drop_conn();
				B.conn = fd;
				LOG("HBRIDGE: device connected");
			}
		}
		if (B.conn >= 0 && np > 1 && (p[1].revents & (POLLIN | POLLHUP | POLLERR))) {
			uint8_t buf[HB_MAX_MSG + 4];
			int n = (int)recv(B.conn, buf, sizeof buf, 0);
			if (n <= 0) { LOG("HBRIDGE: device disconnected"); drop_conn(); }
			else handle_packet(buf, n);
		}
		for (int i = 0; i < MAX_CH; i++) {
			if (B.ch[i].used && B.ch[i].waiting) cam_try_wait(&B.ch[i]);
			if (B.ch[i].used) net_flush_recv(&B.ch[i]);
		}
	}
	drop_conn();
	return NULL;
}

JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM *vm, void *reserved)
{
	(void)reserved;
	B.vm = vm;
	return JNI_VERSION_1_6;
}

JNIEXPORT jint JNICALL Java_org_qembian_hosted_HostBridge_nativeStart(JNIEnv *env, jclass cls, jstring jpath,
                                                                     jstring jzone, jint tzOff, jint dst)
{
	(void)cls;
	pthread_mutex_lock(&B.lock);
	if (B.run) { pthread_mutex_unlock(&B.lock); return -EBUSY; }
	if (!B.camcls) {
		jclass local = (*env)->FindClass(env, "org/qembian/hosted/HostCamera");
		if (local) B.camcls = (*env)->NewGlobalRef(env, local);
	}
	const char *path = (*env)->GetStringUTFChars(env, jpath, 0);
	const char *zone = jzone ? (*env)->GetStringUTFChars(env, jzone, 0) : "";
	if (!path || strlen(path) >= sizeof B.path) {
		if (path) (*env)->ReleaseStringUTFChars(env, jpath, path);
		if (jzone) (*env)->ReleaseStringUTFChars(env, jzone, zone);
		pthread_mutex_unlock(&B.lock);
		return -EINVAL;
	}
	memset(&B.ch, 0, sizeof B.ch);
	memset(B.owner, 0, sizeof B.owner);
	strncpy(B.path, path, sizeof B.path - 1);
	strncpy(B.zone, zone ? zone : "", sizeof B.zone - 1);
	B.tz_off = tzOff; B.dst = dst;
	(*env)->ReleaseStringUTFChars(env, jpath, path);
	if (jzone) (*env)->ReleaseStringUTFChars(env, jzone, zone);
	unlink(B.path);
	B.listen = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
	if (B.listen < 0) { pthread_mutex_unlock(&B.lock); return -errno; }
	struct sockaddr_un un;
	memset(&un, 0, sizeof un);
	un.sun_family = AF_UNIX;
	strncpy(un.sun_path, B.path, sizeof un.sun_path - 1);
	if (bind(B.listen, (struct sockaddr *)&un, sizeof un) < 0 || listen(B.listen, 4) < 0) {
		int e = errno; close(B.listen); B.listen = -1;
		pthread_mutex_unlock(&B.lock);
		return -e;
	}
	B.conn = -1;
	B.run = 1;
	if (pthread_create(&B.th, NULL, bridge_thread, NULL) != 0) {
		B.run = 0; close(B.listen); B.listen = -1;
		pthread_mutex_unlock(&B.lock);
		return -errno;
	}
	pthread_mutex_unlock(&B.lock);
	return 0;
}

JNIEXPORT void JNICALL Java_org_qembian_hosted_HostBridge_nativeStop(JNIEnv *env, jclass cls)
{
	(void)env; (void)cls;
	pthread_mutex_lock(&B.lock);
	if (!B.run) { pthread_mutex_unlock(&B.lock); return; }
	B.run = 0;
	if (B.listen >= 0) shutdown(B.listen, SHUT_RDWR);
	if (B.conn >= 0) shutdown(B.conn, SHUT_RDWR);
	pthread_mutex_unlock(&B.lock);
	pthread_join(B.th, NULL);
	pthread_mutex_lock(&B.lock);
	if (B.listen >= 0) close(B.listen);
	B.listen = -1;
	unlink(B.path);
	pthread_mutex_unlock(&B.lock);
}

__attribute__((constructor)) static void bridge_init(void)
{
	pthread_mutex_init(&B.lock, NULL);
	B.listen = B.conn = -1;
}
