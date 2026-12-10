package com.gamescrcpy.companion

import android.text.InputType
import android.text.TextUtils
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView

// The list of what was copied lately, shown on the phone. This side only shows it and asks: tapping an
// entry asks the computer to paste it, and the words that arrive back are the computer's.
class ClipboardPanel(
    private val ui: Ui,
    private val list: ClipboardList,
    private val onClose: () -> Unit = {},
    private val paste: Boolean = false,
    scrolling: Boolean = true,
) {
    private val root: LinearLayout = ui.column(Look.SPACE_MD)
    private val rows: LinearLayout = ui.column(Look.SPACE_SM)
    private val note: TextView = ui.text(Look.CAPTION, ui.palette.textTertiary)
    private var editing: Long? = null

    val view: View
        get() = root

    init {
        root.setPadding(ui.px(Look.SPACE_MD), ui.px(Look.SPACE_SM), ui.px(Look.SPACE_MD), ui.px(Look.SPACE_SM))
        val head = ui.row(Look.SPACE_SM)
        head.addView(ui.text(Look.LABEL, ui.palette.textPrimary, R.string.clipboard_title), weighted())
        head.addView(ui.button(ButtonKind.GHOST, R.string.clipboard_clear).apply {
            setOnClickListener { list.cleared() }
        })
        head.addView(ui.button(ButtonKind.SECONDARY, R.string.action_close).apply { setOnClickListener { onClose() } })
        root.addView(head, wide())
        if (scrolling) {
            // Inside the input method the panel has a height of its own, so the list scrolls there.
            val sheet = ScrollView(ui.context).apply {
                isVerticalScrollBarEnabled = false
                addView(rows, ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                    ViewGroup.LayoutParams.WRAP_CONTENT))
            }
            root.addView(sheet, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f))
        } else {
            // On a page the whole page scrolls, so a list of its own would fight it.
            root.addView(rows, wide())
        }
        root.addView(note, wide())
        refresh()
    }

    fun refresh() {
        val editingId = editing
        if (editingId != null) {
            return
        }
        rows.removeAllViews()
        val entries = list.entries
        if (entries.isEmpty()) {
            rows.addView(ui.text(Look.BODY, ui.palette.textSecondary, R.string.clipboard_empty).apply {
                setPaddingRelative(0, ui.px(Look.SPACE_SM), 0, 0)
            })
        }
        for (line in entries) {
            rows.addView(row(line), wide())
        }
        note.setText(
            when {
                !list.connected -> R.string.clipboard_disconnected
                paste -> R.string.clipboard_tap_to_paste
                else -> R.string.clipboard_note
            },
        )
    }

    private fun row(line: ClipboardLine): View {
        val card = ui.card(gap = Look.SPACE_XXS)
        val head = ui.row(Look.SPACE_SM)
        val words = ui.text(Look.BODY, ui.palette.textPrimary).apply {
            text = line.text
            maxLines = if (paste) 2 else 3
            ellipsize = TextUtils.TruncateAt.END
        }
        head.addView(words, weighted())
        card.addView(head, wide())
        val actions = ui.row(Look.SPACE_XS)
        actions.gravity = Gravity.END or Gravity.CENTER_VERTICAL
        actions.addView(ui.button(ButtonKind.GHOST, R.string.clipboard_edit).apply {
            setOnClickListener { startEditing(line) }
        })
        actions.addView(ui.button(ButtonKind.GHOST, R.string.clipboard_delete).apply {
            setOnClickListener { list.deleted(line.id) }
        })
        card.addView(actions, wide())
        if (paste) {
            card.isClickable = true
            card.isFocusable = true
            card.background = ui.pressable(ui.cardBackground(), Look.RADIUS_XL)
            card.setOnClickListener {
                list.pasted(line.id)
                onClose()
            }
        }
        return card
    }

    private fun startEditing(line: ClipboardLine) {
        editing = line.id
        rows.removeAllViews()
        val field = EditText(ui.context).apply {
            setText(line.text)
            inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_FLAG_MULTI_LINE
            setTextColor(ui.palette.textPrimary)
            setHintTextColor(ui.palette.textTertiary)
            setBackground(ui.rounded(ui.palette.bgSunken, Look.RADIUS_MD, ui.palette.strokeDefault))
            setPadding(ui.px(Look.SPACE_MD), ui.px(Look.SPACE_SM), ui.px(Look.SPACE_MD), ui.px(Look.SPACE_SM))
            minLines = 3
            maxLines = 8
        }
        rows.addView(field, wide())
        val actions = ui.row(Look.SPACE_SM)
        actions.gravity = Gravity.END or Gravity.CENTER_VERTICAL
        actions.addView(ui.button(ButtonKind.GHOST, R.string.action_cancel).apply {
            setOnClickListener {
                editing = null
                refresh()
            }
        })
        actions.addView(ui.button(ButtonKind.PRIMARY, R.string.action_save).apply {
            setOnClickListener {
                list.edited(line.id, field.text.toString())
                editing = null
                refresh()
            }
        })
        rows.addView(actions, wide())
        field.requestFocus()
    }

    private fun wide(): LinearLayout.LayoutParams =
        LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT)

    private fun weighted(): LinearLayout.LayoutParams =
        LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f)
}
