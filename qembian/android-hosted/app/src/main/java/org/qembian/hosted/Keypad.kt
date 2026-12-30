// Keypad.kt: the virtual keypad for a phone without a touchscreen. Each button sends the Symbian scan
// code from the firmware import (keys.json, written from the device keymap). The layout follows the
// N95 front: softkeys, menu, directional pad, clear, call, end, and the numeric keys.
package org.qembian.hosted

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.RectF
import android.view.HapticFeedbackConstants
import android.view.MotionEvent
import android.view.View

class Keypad(context: Context, var keys: List<HwKey>) : View(context) {
    private data class Cell(val key: String, val label: String, val col: Int, val row: Int, val span: Int = 1)

    // row, col on a 3-column grid. Selection sits in the middle of the directional pad.
    private val cells = listOf(
        Cell("lsk", "LSK", 0, 0), Cell("menu", "Menu", 1, 0), Cell("rsk", "RSK", 2, 0),
        Cell("up", "▲", 1, 1),
        Cell("left", "◀", 0, 2), Cell("ok", "OK", 1, 2), Cell("right", "▶", 2, 2),
        Cell("down", "▼", 1, 3),
        Cell("call", "Call", 0, 4), Cell("clear", "C", 1, 4), Cell("end", "End", 2, 4),
        Cell("1", "1", 0, 5), Cell("2", "2", 1, 5), Cell("3", "3", 2, 5),
        Cell("4", "4", 0, 6), Cell("5", "5", 1, 6), Cell("6", "6", 2, 6),
        Cell("7", "7", 0, 7), Cell("8", "8", 1, 7), Cell("9", "9", 2, 7),
        Cell("star", "*", 0, 8), Cell("0", "0", 1, 8), Cell("hash", "#", 2, 8),
    )
    private val rows = 9
    private val fill = Paint(Paint.ANTI_ALIAS_FLAG)
    private val text = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = 0xFFE8E8E8.toInt()
        textAlign = Paint.Align.CENTER
    }
    private var pressed = -1

    private fun scanOf(key: String) = keys.firstOrNull { it.key == key }?.scan

    private fun rect(c: Cell, w: Float, h: Float): RectF {
        val cw = w / 3f
        val ch = h / rows
        val pad = minOf(cw, ch) * 0.08f
        return RectF(c.col * cw + pad, c.row * ch + pad, (c.col + c.span) * cw - pad, (c.row + 1) * ch - pad)
    }

    override fun onDraw(c: Canvas) {
        val w = width.toFloat()
        val h = height.toFloat()
        text.textSize = (h / rows) * 0.38f
        for ((i, cell) in cells.withIndex()) {
            val r = rect(cell, w, h)
            fill.color = when {
                i == pressed -> 0xFF3A3A3A.toInt()
                cell.key == "call" -> 0xFF1B5E20.toInt()
                cell.key == "end" -> 0xFF7F1D1D.toInt()
                else -> 0xFF1C1C1C.toInt()
            }
            c.drawRoundRect(r, 12f, 12f, fill)
            val y = r.centerY() - (text.descent() + text.ascent()) / 2f
            c.drawText(cell.label, r.centerX(), y, text)
        }
    }

    private fun hit(x: Float, y: Float): Int {
        val w = width.toFloat()
        val h = height.toFloat()
        return cells.indexOfFirst { rect(it, w, h).contains(x, y) }
    }

    @SuppressLint("ClickableViewAccessibility")
    override fun onTouchEvent(e: MotionEvent): Boolean {
        when (e.actionMasked) {
            MotionEvent.ACTION_DOWN -> {
                val i = hit(e.x, e.y)
                val scan = if (i >= 0) scanOf(cells[i].key) else null
                if (scan != null) {
                    pressed = i
                    performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY)
                    Gl.key(scan, true)
                    invalidate()
                }
            }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                if (pressed >= 0) scanOf(cells[pressed].key)?.let { Gl.key(it, false) }
                pressed = -1
                invalidate()
            }
        }
        return true
    }
}
