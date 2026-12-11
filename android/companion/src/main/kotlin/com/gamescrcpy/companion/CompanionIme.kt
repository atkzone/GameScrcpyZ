package com.gamescrcpy.companion

import android.graphics.drawable.ColorDrawable
import android.graphics.drawable.Drawable
import android.graphics.drawable.LayerDrawable
import android.inputmethodservice.InputMethodService
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import android.text.TextUtils
import android.view.Gravity
import android.view.KeyEvent
import android.view.View
import android.view.ViewGroup
import android.view.inputmethod.EditorInfo
import android.widget.LinearLayout
import android.widget.Space
import android.widget.TextView

class CompanionIme : InputMethodService(), ImeTarget {
    private val main = Handler(Looper.getMainLooper())
    private val fallback = ImeFallback(FALLBACK_MILLIS)
    private val check = Runnable { checkConnection() }
    private val stateListener = CompanionState.Listener { main.post { connectionChanged() } }
    private val hostWatcher: () -> Unit = { main.post { placeHint() } }
    private val optionsListener = PhoneOptions.Listener { main.post { placeHint() } }
    private var strip: TextView? = null
    private var panel: ClipboardPanel? = null
    private var panelHost: LinearLayout? = null
    private var bar: View? = null
    private var onTop = false
    private val clipboard = ClipboardList.of()
    private val clipboardWatcher = ClipboardList.Listener { main.post { panel?.refresh() } }

    override fun onCreate() {
        super.onCreate()
        ImeBridge.attach(this)
        CompanionState.addListener(stateListener)
        ImeBridge.watchHost(hostWatcher)
        PhoneOptions.of(this).addListener(optionsListener)
        clipboard.addListener(clipboardWatcher)
        connectionChanged()
    }

    override fun onDestroy() {
        main.removeCallbacksAndMessages(null)
        CompanionState.removeListener(stateListener)
        ImeBridge.unwatchHost(hostWatcher)
        PhoneOptions.of(this).removeListener(optionsListener)
        clipboard.removeListener(clipboardWatcher)
        ImeBridge.detach(this)
        strip = null
        super.onDestroy()
    }

    override fun onCreateInputView(): View {
        onTop = wantsTop()
        strip = null
        panel = null
        panelHost = null
        bar = null
        if (onTop) {
            return Space(this)
        }
        val ui = Ui(this, Look.palette(this, null))
        val face = ColorDrawable(ui.palette.bgElevated)
        val edge = ColorDrawable(ui.palette.strokeSubtle)
        val root = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        // The right edge carries the phone's own keyboard icon in the navigation bar, so the strip
        // stops short of it: the clipboard control sits inset from the edge instead of on top of it,
        // and the inset is the icon's own width rather than a spacing step.
        val row = ui.row(Look.SPACE_XS).apply {
            setPaddingRelative(ui.px(Look.SPACE_MD), ui.px(Look.SPACE_XS),
                ui.px(NAV_KEYBOARD_ICON_DP + Look.SPACE_XS), ui.px(Look.SPACE_XS))
            background = LayerDrawable(arrayOf<Drawable>(face, edge)).apply {
                setLayerGravity(1, Gravity.TOP or Gravity.FILL_HORIZONTAL)
                setLayerHeight(1, ui.px(Look.STROKE))
            }
        }
        val view = ui.text(Look.LABEL, ui.palette.textPrimary).apply {
            gravity = Gravity.CENTER_VERTICAL
            minHeight = ui.px(STRIP_HEIGHT_DP)
            // One line that ends in an ellipsis: the words never run under the clipboard control.
            maxLines = 1
            ellipsize = TextUtils.TruncateAt.END
            ui.lead(this, R.drawable.ic_keyboard, ui.palette.accent)
            setOnClickListener { switchToPhoneKeyboard() }
        }
        row.addView(view, LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f))
        // The list of what was copied is one tap away from typing, which is where a paste is wanted.
        row.addView(ui.button(ButtonKind.GHOST, R.string.clipboard_open, R.drawable.ic_clipboard).apply {
            // Narrower than a normal button: this one shares the strip with the sentence beside it.
            setPaddingRelative(ui.px(Look.SPACE_SM), 0, ui.px(Look.SPACE_SM), 0)
            setOnClickListener { toggleClipboard() }
        })
        root.addView(row, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
            ViewGroup.LayoutParams.WRAP_CONTENT))
        val host = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            visibility = View.GONE
            setBackgroundColor(ui.palette.bgElevated)
        }
        root.addView(host, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0))
        strip = view
        bar = row
        panelHost = host
        refreshStrip()
        return root
    }

    override fun onEvaluateFullscreenMode(): Boolean = false

    override fun onEvaluateInputViewShown(): Boolean {
        super.onEvaluateInputViewShown()
        return true
    }

    override fun onShowInputRequested(flags: Int, configChange: Boolean): Boolean = true

    override fun onStartInputView(info: EditorInfo, restarting: Boolean) {
        super.onStartInputView(info, restarting)
        ImeBridge.report(InputBoxes.of(info.inputType, info.imeOptions))
        refreshStrip()
    }

    override fun onFinishInputView(finishingInput: Boolean) {
        ImeBridge.report(InputBox.HIDDEN)
        super.onFinishInputView(finishingInput)
    }

    override fun onFinishInput() {
        ImeBridge.report(InputBox.HIDDEN)
        super.onFinishInput()
    }

    override fun commit(text: String) {
        main.post { currentInputConnection?.commitText(text, 1) }
    }

    override fun perform(action: Int) {
        main.post { performNow(action) }
    }

    override fun switchBack() {
        main.post { switchToPhoneKeyboard() }
    }

    private fun wantsTop(): Boolean = PhoneOptions.of(this).imeBar == ImeBar.TOP && ImeBridge.topHost

    private fun placeHint() {
        if (wantsTop() != onTop) {
            setInputView(onCreateInputView())
        }
    }

    private fun toggleClipboard() {
        val host = panelHost ?: return
        if (host.visibility == View.VISIBLE) {
            hideClipboard()
            return
        }
        val ui = Ui(this, Look.palette(this, null))
        val made = ClipboardPanel(ui, clipboard, { hideClipboard() }, paste = true)
        host.removeAllViews()
        host.addView(made.view, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
            ui.px(PANEL_HEIGHT_DP)))
        host.layoutParams = LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
            ui.px(PANEL_HEIGHT_DP))
        host.visibility = View.VISIBLE
        bar?.visibility = View.GONE
        panel = made
    }

    private fun hideClipboard() {
        panelHost?.visibility = View.GONE
        panelHost?.removeAllViews()
        bar?.visibility = View.VISIBLE
        panel = null
    }

    private fun performNow(action: Int) {
        val connection = currentInputConnection ?: return
        when (action) {
            EditorInfo.IME_ACTION_UNSPECIFIED -> sendKeyChar('\n')
            EditorInfo.IME_ACTION_NONE -> sendDownUpKeyEvents(KeyEvent.KEYCODE_ENTER)
            else -> connection.performEditorAction(action)
        }
    }

    private fun connectionChanged() {
        main.removeCallbacks(check)
        refreshStrip()
        val delay = fallback.update(CompanionState.connected, SystemClock.uptimeMillis()) ?: return
        main.postDelayed(check, delay + 1) // source-rule-allow R9: going back to the phone's keyboard a few seconds after the computer is gone is the behaviour
    }

    private fun checkConnection() {
        if (fallback.due(CompanionState.connected, SystemClock.uptimeMillis())) {
            switchToPhoneKeyboard()
        } else {
            connectionChanged()
        }
    }

    private fun switchToPhoneKeyboard() {
        if (!switchToPreviousInputMethod()) {
            switchToNextInputMethod(false)
        }
    }

    private fun refreshStrip() {
        val view = strip ?: return
        view.setText(if (CompanionState.connected) R.string.ime_typing else R.string.ime_waiting)
    }

    private companion object {
        const val FALLBACK_MILLIS = 5_000L
        const val STRIP_HEIGHT_DP = 32f
        // The phone's own keyboard icon in the navigation bar is a 48 dp touch target, and it is drawn
        // by the system over the right end of this strip: anything within it is covered.
        const val NAV_KEYBOARD_ICON_DP = 48f
        const val PANEL_HEIGHT_DP = 220f
    }
}
