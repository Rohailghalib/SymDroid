/* hostednet.c: userspace IPv4 NAT for the hosted phone on Android (docs/hostbridge/net.md (c1),
 * docs/hosted-eka2/android/plan.md M4: plain app sockets). The phone program already speaks packet
 * data on HOST_NET_TUN=fd:N (src/hosted/variant/hmodem.cpp): one bare IPv4 datagram per read/write,
 * as a TUN with IFF_NO_PI. An untrusted Android app cannot open /dev/net/tun, so the app gives the
 * child one end of a SOCK_DGRAM Unix socketpair and this file NATs the other end onto Android
 * sockets (TCP, UDP, ICMP echo). Original work for qembian. */
#define _GNU_SOURCE
#include <jni.h>
#include <android/log.h>
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#define LOG(...) __android_log_print(ANDROID_LOG_INFO, "qembian-hosted", __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, "qembian-hosted", __VA_ARGS__)

enum { PHONE = 0x0a00020f, GW = 0x0a000202, DNSVIP = 0x0a000203 }; /* 10.0.2.15 / .2 / .3 */
enum { MAX_TCP = 48, MAX_UDP = 48, MAX_ICMP = 16, MSS = 1360, MTU = 1400 };

static uint16_t csum(const void *p, int n, uint32_t acc)
{
	const uint8_t *b = p;
	while (n > 1) { acc += (uint32_t)b[0] << 8 | b[1]; b += 2; n -= 2; }
	if (n) acc += (uint32_t)b[0] << 8;
	while (acc >> 16) acc = (acc & 0xffff) + (acc >> 16);
	return (uint16_t)~acc;
}

static uint16_t ip_csum(uint8_t *ip, int ihl) { return csum(ip, ihl, 0); }

static uint16_t l4_csum(uint32_t src, uint32_t dst, uint8_t proto, const uint8_t *l4, int n)
{
	uint8_t ph[12];
	ph[0] = src >> 24; ph[1] = src >> 16; ph[2] = src >> 8; ph[3] = src;
	ph[4] = dst >> 24; ph[5] = dst >> 16; ph[6] = dst >> 8; ph[7] = dst;
	ph[8] = 0; ph[9] = proto; ph[10] = (uint8_t)(n >> 8); ph[11] = (uint8_t)n;
	return csum(l4, n, csum(ph, 12, 0) ^ 0xffff);
}

static void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void put32(uint8_t *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static uint16_t get16(const uint8_t *p) { return (uint16_t)((p[0] << 8) | p[1]); }
static uint32_t get32(const uint8_t *p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }

static uint32_t now_ms(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint32_t)(ts.tv_sec * 1000u + ts.tv_nsec / 1000000u);
}

static int set_nonblock(int fd)
{
	int f = fcntl(fd, F_GETFL, 0);
	return f < 0 ? -1 : fcntl(fd, F_SETFL, f | O_NONBLOCK);
}

struct tcp_sess {
	int used, fd, connecting;
	uint32_t dip, gseq, lseq, lack;
	uint16_t gp, dp, gwin;
	uint32_t idle;
	uint8_t pending[MSS];
	int plen, psent;
};

struct udp_sess {
	int used, fd;
	uint32_t dip;
	uint16_t gp, dp;
	uint32_t idle;
};

struct icmp_sess {
	int used, fd;
	uint16_t id, seq;
	uint32_t dip, idle;
	uint8_t echo[MTU];
	int elen;
};

static struct {
	int guest, run, pipe_wake[2];
	pthread_t th;
	pthread_mutex_t lock;
	uint32_t dns[4];
	int ndns;
	struct tcp_sess tcp[MAX_TCP];
	struct udp_sess udp[MAX_UDP];
	struct icmp_sess icmp[MAX_ICMP];
	uint32_t tx, rx, drop;
} N;

static void send_guest(const uint8_t *pkt, int n)
{
	if (n < 20 || n > MTU + 20) { N.drop++; return; }
	if (send(N.guest, pkt, (size_t)n, 0) == n) N.tx++;
	else N.drop++;
}

static int build_ip(uint8_t *out, uint32_t src, uint32_t dst, uint8_t proto, const uint8_t *l4, int l4n)
{
	int n = 20 + l4n;
	memset(out, 0, 20);
	out[0] = 0x45;
	put16(out + 2, (uint16_t)n);
	put16(out + 4, (uint16_t)(now_ms() & 0xffff));
	out[8] = 64;
	out[9] = proto;
	put32(out + 12, src);
	put32(out + 16, dst);
	put16(out + 10, ip_csum(out, 20));
	memcpy(out + 20, l4, (size_t)l4n);
	return n;
}

static void send_tcp(struct tcp_sess *s, uint8_t flags, const uint8_t *data, int dn)
{
	uint8_t l4[20 + MSS], pkt[20 + 20 + MSS];
	int l4n = 20 + dn;
	memset(l4, 0, 20);
	put16(l4, s->dp);
	put16(l4 + 2, s->gp);
	put32(l4 + 4, s->lseq);
	put32(l4 + 8, s->gseq);
	l4[12] = 0x50;
	l4[13] = flags;
	put16(l4 + 14, 65535);
	if (dn) memcpy(l4 + 20, data, (size_t)dn);
	put16(l4 + 16, l4_csum(s->dip, PHONE, 6, l4, l4n));
	send_guest(pkt, build_ip(pkt, s->dip, PHONE, 6, l4, l4n));
	if (flags & 0x02) s->lseq++;		/* SYN */
	if (flags & 0x01) s->lseq++;		/* FIN */
	s->lseq += (uint32_t)dn;
}

static void send_rst(uint32_t dip, uint16_t dp, uint16_t gp, uint32_t seq, uint32_t ack)
{
	struct tcp_sess t;
	memset(&t, 0, sizeof t);
	t.dip = dip; t.dp = dp; t.gp = gp; t.lseq = seq; t.gseq = ack;
	send_tcp(&t, 0x14, NULL, 0);	/* RST|ACK; send_tcp bumps lseq for no flag here except we used 0x14 */
}

static struct tcp_sess *tcp_find(uint16_t gp, uint32_t dip, uint16_t dp)
{
	for (int i = 0; i < MAX_TCP; i++)
		if (N.tcp[i].used && N.tcp[i].gp == gp && N.tcp[i].dip == dip && N.tcp[i].dp == dp)
			return &N.tcp[i];
	return NULL;
}

static struct tcp_sess *tcp_alloc(void)
{
	for (int i = 0; i < MAX_TCP; i++)
		if (!N.tcp[i].used) return &N.tcp[i];
	return NULL;
}

static void tcp_close(struct tcp_sess *s)
{
	if (s->fd >= 0) close(s->fd);
	memset(s, 0, sizeof *s);
	s->fd = -1;
}

static uint32_t map_dst(uint32_t dip)
{
	if (dip == GW) return 0x7f000001;	/* gateway -> localhost */
	return dip;
}

static void tcp_connect_done(struct tcp_sess *s)
{
	int err = 0;
	socklen_t el = sizeof err;
	getsockopt(s->fd, SOL_SOCKET, SO_ERROR, &err, &el);
	s->connecting = 0;
	if (err) {
		send_rst(s->dip, s->dp, s->gp, 0, s->gseq);
		tcp_close(s);
		return;
	}
	send_tcp(s, 0x12, NULL, 0);	/* SYN|ACK */
}

static void handle_tcp(const uint8_t *ip, int ihl, const uint8_t *l4, int l4n)
{
	(void)ihl;
	if (l4n < 20) return;
	int off = (l4[12] >> 4) * 4;
	if (off < 20 || off > l4n) return;
	uint16_t gp = get16(l4), dp = get16(l4 + 2);
	uint32_t seq = get32(l4 + 4), ack = get32(l4 + 8);
	uint8_t flags = l4[13];
	uint16_t win = get16(l4 + 14);
	const uint8_t *data = l4 + off;
	int dn = l4n - off;
	uint32_t dip = get32(ip + 16);
	struct tcp_sess *s = tcp_find(gp, dip, dp);

	if (flags & 0x04) {	/* RST */
		if (s) tcp_close(s);
		return;
	}
	if ((flags & 0x02) && !(flags & 0x10)) {	/* SYN */
		if (s) tcp_close(s);
		s = tcp_alloc();
		if (!s) { send_rst(dip, dp, gp, 0, seq + 1); return; }
		memset(s, 0, sizeof *s);
		s->used = 1;
		s->gp = gp; s->dp = dp; s->dip = dip;
		s->gseq = seq + 1;
		s->lseq = 0x51454d00u ^ now_ms() ^ ((uint32_t)gp << 16) ^ dp;
		s->gwin = win ? win : 8192;
		s->idle = now_ms();
		s->fd = socket(AF_INET, SOCK_STREAM, 0);
		if (s->fd < 0) { tcp_close(s); send_rst(dip, dp, gp, 0, s->gseq); return; }
		set_nonblock(s->fd);
		struct sockaddr_in sa;
		memset(&sa, 0, sizeof sa);
		sa.sin_family = AF_INET;
		sa.sin_port = htons(dp);
		sa.sin_addr.s_addr = htonl(map_dst(dip));
		int r = connect(s->fd, (struct sockaddr *)&sa, sizeof sa);
		if (r == 0) tcp_connect_done(s);
		else if (errno == EINPROGRESS) s->connecting = 1;
		else { tcp_close(s); send_rst(dip, dp, gp, 0, seq + 1); }
		return;
	}
	if (!s) {
		if (!(flags & 0x04)) send_rst(dip, dp, gp, ack, seq + (uint32_t)dn);
		return;
	}
	s->idle = now_ms();
	s->gwin = win;
	if (s->connecting) return;
	if (flags & 0x10) s->lack = ack;
	if (dn && seq == s->gseq) {
		int w = (int)send(s->fd, data, (size_t)dn, MSG_NOSIGNAL);
		if (w > 0) s->gseq += (uint32_t)w;
		send_tcp(s, 0x10, NULL, 0);
	} else if (dn) {
		send_tcp(s, 0x10, NULL, 0);	/* ACK current gseq: guest retransmits */
	}
	if (flags & 0x01) {	/* FIN */
		if (seq + (uint32_t)dn == s->gseq) s->gseq++;
		shutdown(s->fd, SHUT_WR);
		send_tcp(s, 0x11, NULL, 0);	/* FIN|ACK */
		tcp_close(s);
	}
}

static struct udp_sess *udp_find(uint16_t gp, uint32_t dip, uint16_t dp)
{
	for (int i = 0; i < MAX_UDP; i++)
		if (N.udp[i].used && N.udp[i].gp == gp && N.udp[i].dip == dip && N.udp[i].dp == dp)
			return &N.udp[i];
	return NULL;
}

static void handle_udp(const uint8_t *ip, const uint8_t *l4, int l4n)
{
	if (l4n < 8) return;
	uint16_t gp = get16(l4), dp = get16(l4 + 2), ulen = get16(l4 + 4);
	if (ulen < 8 || ulen > l4n) return;
	const uint8_t *data = l4 + 8;
	int dn = ulen - 8;
	uint32_t dip = get32(ip + 16);
	uint32_t real = dip;
	uint16_t rport = dp;
	if (dip == DNSVIP && dp == 53 && N.ndns) real = N.dns[0];
	else real = map_dst(dip);
	struct udp_sess *s = udp_find(gp, dip, dp);
	if (!s) {
		for (int i = 0; i < MAX_UDP; i++) if (!N.udp[i].used) { s = &N.udp[i]; break; }
		if (!s) return;
		memset(s, 0, sizeof *s);
		s->fd = socket(AF_INET, SOCK_DGRAM, 0);
		if (s->fd < 0) return;
		set_nonblock(s->fd);
		s->used = 1; s->gp = gp; s->dp = dp; s->dip = dip;
	}
	s->idle = now_ms();
	struct sockaddr_in sa;
	memset(&sa, 0, sizeof sa);
	sa.sin_family = AF_INET;
	sa.sin_port = htons(rport);
	sa.sin_addr.s_addr = htonl(real);
	sendto(s->fd, data, (size_t)dn, 0, (struct sockaddr *)&sa, sizeof sa);
}

static void handle_icmp(const uint8_t *ip, int tot, const uint8_t *l4, int l4n)
{
	if (l4n < 8 || l4[0] != 8) return;	/* echo request */
	uint32_t dip = get32(ip + 16);
	uint16_t id = get16(l4 + 4), seq = get16(l4 + 6);
	if (dip == GW) {
		uint8_t reply[MTU], pkt[MTU + 20];
		if (l4n > MTU) return;
		memcpy(reply, l4, (size_t)l4n);
		reply[0] = 0;
		put16(reply + 2, 0);
		put16(reply + 2, csum(reply, l4n, 0));
		send_guest(pkt, build_ip(pkt, GW, PHONE, 1, reply, l4n));
		return;
	}
	struct icmp_sess *s = NULL;
	for (int i = 0; i < MAX_ICMP; i++) if (!N.icmp[i].used) { s = &N.icmp[i]; break; }
	if (!s) return;
	memset(s, 0, sizeof *s);
	s->fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_ICMP);
	if (s->fd < 0) s->fd = socket(AF_INET, SOCK_RAW, IPPROTO_ICMP);
	if (s->fd < 0) {
		/* no ICMP socket: TCP connect to port 80 as a reachability stand-in, then echo the reply */
		int fd = socket(AF_INET, SOCK_STREAM, 0);
		if (fd < 0) return;
		set_nonblock(fd);
		struct sockaddr_in sa;
		memset(&sa, 0, sizeof sa);
		sa.sin_family = AF_INET;
		sa.sin_port = htons(80);
		sa.sin_addr.s_addr = htonl(dip);
		connect(fd, (struct sockaddr *)&sa, sizeof sa);
		struct pollfd p = { fd, POLLOUT, 0 };
		int ok = poll(&p, 1, 800) > 0;
		if (ok) {
			int err = 0; socklen_t el = sizeof err;
			getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &el);
			ok = err == 0;
		}
		close(fd);
		if (!ok) return;
		uint8_t reply[MTU], pkt[MTU + 20];
		if (l4n > MTU) return;
		memcpy(reply, l4, (size_t)l4n);
		reply[0] = 0;
		put16(reply + 2, 0);
		put16(reply + 2, csum(reply, l4n, 0));
		send_guest(pkt, build_ip(pkt, dip, PHONE, 1, reply, l4n));
		return;
	}
	set_nonblock(s->fd);
	s->used = 1; s->id = id; s->seq = seq; s->dip = dip; s->idle = now_ms();
	s->elen = l4n < MTU ? l4n : MTU;
	memcpy(s->echo, l4, (size_t)s->elen);
	struct sockaddr_in sa;
	memset(&sa, 0, sizeof sa);
	sa.sin_family = AF_INET;
	sa.sin_addr.s_addr = htonl(dip);
	sendto(s->fd, l4, (size_t)l4n, 0, (struct sockaddr *)&sa, sizeof sa);
	(void)tot;
}

static void handle_guest(const uint8_t *pkt, int n)
{
	N.rx++;
	if (n < 20 || (pkt[0] >> 4) != 4) { N.drop++; return; }
	int ihl = (pkt[0] & 0xf) * 4;
	int tot = get16(pkt + 2);
	if (ihl < 20 || tot < ihl || tot > n) { N.drop++; return; }
	if (get32(pkt + 12) != PHONE) { N.drop++; return; }
	if (get16(pkt + 6) & 0x3fff) { N.drop++; return; }	/* fragments */
	const uint8_t *l4 = pkt + ihl;
	int l4n = tot - ihl;
	if (pkt[9] == 6) handle_tcp(pkt, 0, l4, l4n);
	else if (pkt[9] == 17) handle_udp(pkt, l4, l4n);
	else if (pkt[9] == 1) handle_icmp(pkt, tot, l4, l4n);
	else N.drop++;
}

static void tcp_from_host(struct tcp_sess *s)
{
	if (s->connecting) { tcp_connect_done(s); return; }
	uint8_t buf[MSS];
	int n = (int)recv(s->fd, buf, sizeof buf, 0);
	if (n > 0) {
		send_tcp(s, 0x18, buf, n);	/* PSH|ACK */
		s->idle = now_ms();
		return;
	}
	if (n == 0) {
		send_tcp(s, 0x11, NULL, 0);
		tcp_close(s);
		return;
	}
	if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
		send_rst(s->dip, s->dp, s->gp, s->lseq, s->gseq);
		tcp_close(s);
	}
}

static void udp_from_host(struct udp_sess *s)
{
	uint8_t buf[MTU], l4[MTU], pkt[MTU + 20];
	struct sockaddr_in sa;
	socklen_t sl = sizeof sa;
	int n = (int)recvfrom(s->fd, buf, sizeof buf, 0, (struct sockaddr *)&sa, &sl);
	if (n < 0) return;
	int l4n = 8 + n;
	memset(l4, 0, 8);
	put16(l4, s->dp);
	put16(l4 + 2, s->gp);
	put16(l4 + 4, (uint16_t)l4n);
	memcpy(l4 + 8, buf, (size_t)n);
	put16(l4 + 6, l4_csum(s->dip, PHONE, 17, l4, l4n));
	send_guest(pkt, build_ip(pkt, s->dip, PHONE, 17, l4, l4n));
	s->idle = now_ms();
}

static void icmp_from_host(struct icmp_sess *s)
{
	uint8_t buf[MTU], pkt[MTU + 20];
	int n = (int)recv(s->fd, buf, sizeof buf, 0);
	if (n < 8) { close(s->fd); memset(s, 0, sizeof *s); s->fd = -1; return; }
	/* SOCK_DGRAM ICMP may already be the echo reply */
	if (buf[0] == 0) {
		send_guest(pkt, build_ip(pkt, s->dip, PHONE, 1, buf, n > MTU ? MTU : n));
	}
	close(s->fd);
	memset(s, 0, sizeof *s);
	s->fd = -1;
}

static void expire(uint32_t t)
{
	for (int i = 0; i < MAX_TCP; i++)
		if (N.tcp[i].used && t - N.tcp[i].idle > 120000) {
			send_rst(N.tcp[i].dip, N.tcp[i].dp, N.tcp[i].gp, N.tcp[i].lseq, N.tcp[i].gseq);
			tcp_close(&N.tcp[i]);
		}
	for (int i = 0; i < MAX_UDP; i++)
		if (N.udp[i].used && t - N.udp[i].idle > 60000) {
			close(N.udp[i].fd);
			memset(&N.udp[i], 0, sizeof N.udp[i]);
		}
	for (int i = 0; i < MAX_ICMP; i++)
		if (N.icmp[i].used && t - N.icmp[i].idle > 5000) {
			close(N.icmp[i].fd);
			memset(&N.icmp[i], 0, sizeof N.icmp[i]);
		}
}

static void *nat_thread(void *arg)
{
	(void)arg;
	LOG("HNET: userspace NAT running (phone 10.0.2.15, gw 10.0.2.2, dns 10.0.2.3)");
	while (N.run) {
		struct pollfd p[1 + MAX_TCP + MAX_UDP + MAX_ICMP + 1];
		int np = 0;
		p[np++] = (struct pollfd){ N.guest, POLLIN, 0 };
		p[np++] = (struct pollfd){ N.pipe_wake[0], POLLIN, 0 };
		int tcp_i[MAX_TCP], udp_i[MAX_UDP], icmp_i[MAX_ICMP];
		int nt = 0, nu = 0, ni = 0, base_tcp, base_udp, base_icmp;
		base_tcp = np;
		for (int i = 0; i < MAX_TCP; i++) if (N.tcp[i].used) {
			short ev = POLLIN | (N.tcp[i].connecting ? POLLOUT : 0);
			p[np++] = (struct pollfd){ N.tcp[i].fd, ev, 0 };
			tcp_i[nt++] = i;
		}
		base_udp = np;
		for (int i = 0; i < MAX_UDP; i++) if (N.udp[i].used) {
			p[np++] = (struct pollfd){ N.udp[i].fd, POLLIN, 0 };
			udp_i[nu++] = i;
		}
		base_icmp = np;
		for (int i = 0; i < MAX_ICMP; i++) if (N.icmp[i].used) {
			p[np++] = (struct pollfd){ N.icmp[i].fd, POLLIN, 0 };
			icmp_i[ni++] = i;
		}
		int r = poll(p, (nfds_t)np, 500);
		if (!N.run) break;
		uint32_t t = now_ms();
		if (r > 0 && (p[0].revents & POLLIN)) {
			uint8_t buf[2048];
			int n = (int)recv(N.guest, buf, sizeof buf, 0);
			if (n > 0) handle_guest(buf, n);
			else if (n == 0) break;
		}
		if (r > 0 && (p[1].revents & POLLIN)) {
			char b[8];
			read(N.pipe_wake[0], b, sizeof b);
		}
		for (int k = 0; k < nt; k++)
			if (p[base_tcp + k].revents & (POLLIN | POLLOUT | POLLHUP | POLLERR))
				tcp_from_host(&N.tcp[tcp_i[k]]);
		for (int k = 0; k < nu; k++)
			if (p[base_udp + k].revents & POLLIN)
				udp_from_host(&N.udp[udp_i[k]]);
		for (int k = 0; k < ni; k++)
			if (p[base_icmp + k].revents & (POLLIN | POLLERR | POLLHUP))
				icmp_from_host(&N.icmp[icmp_i[k]]);
		expire(t);
	}
	LOG("HNET: NAT stopped rx=%u tx=%u drop=%u", N.rx, N.tx, N.drop);
	return NULL;
}

static void nat_stop_locked(void)
{
	if (!N.run) return;
	N.run = 0;
	if (N.pipe_wake[1] >= 0) write(N.pipe_wake[1], "x", 1);
	pthread_mutex_unlock(&N.lock);
	pthread_join(N.th, NULL);
	pthread_mutex_lock(&N.lock);
	for (int i = 0; i < MAX_TCP; i++) if (N.tcp[i].used) tcp_close(&N.tcp[i]);
	for (int i = 0; i < MAX_UDP; i++) if (N.udp[i].used) close(N.udp[i].fd);
	for (int i = 0; i < MAX_ICMP; i++) if (N.icmp[i].used) close(N.icmp[i].fd);
	if (N.guest >= 0) close(N.guest);
	if (N.pipe_wake[0] >= 0) close(N.pipe_wake[0]);
	if (N.pipe_wake[1] >= 0) close(N.pipe_wake[1]);
	N.guest = N.pipe_wake[0] = N.pipe_wake[1] = -1;
}

JNIEXPORT jint JNICALL Java_org_qembian_hosted_HostNet_nativeStart(JNIEnv *env, jclass cls, jint guestFd, jobjectArray dns)
{
	(void)cls;
	pthread_mutex_lock(&N.lock);
	if (N.run) { pthread_mutex_unlock(&N.lock); return -EBUSY; }
	memset(N.tcp, 0, sizeof N.tcp);
	memset(N.udp, 0, sizeof N.udp);
	memset(N.icmp, 0, sizeof N.icmp);
	N.guest = fcntl(guestFd, F_DUPFD_CLOEXEC, 0);
	if (N.guest < 0) { pthread_mutex_unlock(&N.lock); return -errno; }
	N.ndns = 0;
	N.tx = N.rx = N.drop = 0;
	jsize nd = dns ? (*env)->GetArrayLength(env, dns) : 0;
	for (jsize i = 0; i < nd && N.ndns < 4; i++) {
		jstring s = (jstring)(*env)->GetObjectArrayElement(env, dns, i);
		const char *c = (*env)->GetStringUTFChars(env, s, 0);
		struct in_addr a;
		if (c && inet_aton(c, &a)) N.dns[N.ndns++] = ntohl(a.s_addr);
		(*env)->ReleaseStringUTFChars(env, s, c);
		(*env)->DeleteLocalRef(env, s);
	}
	if (!N.ndns) N.dns[N.ndns++] = 0x08080808;	/* 8.8.8.8 if Android gave none */
	if (pipe(N.pipe_wake) != 0) { pthread_mutex_unlock(&N.lock); return -errno; }
	set_nonblock(N.guest);
	set_nonblock(N.pipe_wake[0]);
	N.run = 1;
	if (pthread_create(&N.th, NULL, nat_thread, NULL) != 0) {
		N.run = 0;
		pthread_mutex_unlock(&N.lock);
		return -errno;
	}
	pthread_mutex_unlock(&N.lock);
	return 0;
}

JNIEXPORT void JNICALL Java_org_qembian_hosted_HostNet_nativeStop(JNIEnv *env, jclass cls)
{
	(void)env; (void)cls;
	pthread_mutex_lock(&N.lock);
	nat_stop_locked();
	pthread_mutex_unlock(&N.lock);
}

JNIEXPORT jlongArray JNICALL Java_org_qembian_hosted_HostNet_nativeStats(JNIEnv *env, jclass cls)
{
	(void)cls;
	jlong v[3] = { N.rx, N.tx, N.drop };
	jlongArray a = (*env)->NewLongArray(env, 3);
	(*env)->SetLongArrayRegion(env, a, 0, 3, v);
	return a;
}

__attribute__((constructor)) static void net_init(void)
{
	pthread_mutex_init(&N.lock, NULL);
	N.guest = N.pipe_wake[0] = N.pipe_wake[1] = -1;
}
