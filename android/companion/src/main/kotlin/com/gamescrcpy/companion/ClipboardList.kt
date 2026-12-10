package com.gamescrcpy.companion

import com.gamescrcpy.protocol.Constants
import com.gamescrcpy.protocol.Enums.ClipboardAction
import com.gamescrcpy.protocol.Messages
import java.util.concurrent.CopyOnWriteArrayList

data class ClipboardLine(val id: Long, val text: String)

// The clipboard list the computer keeps, as this phone shows it. The computer holds the list because
// it is the only side that sees both clipboards; here nothing is decided, only asked for: every action
// goes back as a request and the answer arrives as a new list.
class ClipboardList {
    fun interface Listener {
        fun changed()
    }

    private val lock = Any()
    private val listeners = CopyOnWriteArrayList<Listener>()
    private var lines: List<ClipboardLine> = emptyList()
    private var kept: Int = DEFAULT_RETENTION
    private var next = 1L
    private var send: ((Messages.ClipboardHistoryChange) -> Unit)? = null
    private var from: String? = null

    val entries: List<ClipboardLine>
        get() = synchronized(lock) { lines }

    val retention: Int
        get() = synchronized(lock) { kept }

    val computer: String?
        get() = synchronized(lock) { from }

    val connected: Boolean
        get() = synchronized(lock) { send != null }

    fun addListener(listener: Listener) {
        listeners.addIfAbsent(listener)
    }

    fun removeListener(listener: Listener) {
        listeners.remove(listener)
    }

    fun connect(computer: String?, post: (Messages.ClipboardHistoryChange) -> Unit) {
        synchronized(lock) { send = post; from = computer }
        changed()
    }

    fun disconnect(post: (Messages.ClipboardHistoryChange) -> Unit) {
        synchronized(lock) {
            if (send === post) {
                send = null
                from = null
            }
        }
        changed()
    }

    // The whole list, newest first, whenever the computer says it changed.
    fun snapshot(message: Messages.ClipboardHistory) {
        val incoming = message.entries.map { ClipboardLine(it.id, it.text) }
        synchronized(lock) {
            if (message.retention in 1..MAX_RETENTION) {
                kept = message.retention
            }
            lines = incoming.take(kept)
        }
        changed()
    }

    fun pasted(id: Long): Boolean = request(ClipboardAction.PASTE, id)

    fun edited(id: Long, text: String): Boolean = request(ClipboardAction.EDIT, id, text)

    fun deleted(id: Long): Boolean = request(ClipboardAction.DELETE, id)

    fun cleared(): Boolean = request(ClipboardAction.CLEAR, 0L)

    fun keep(count: Int): Boolean {
        val wanted = count.coerceIn(MIN_RETENTION, MAX_RETENTION)
        synchronized(lock) {
            if (wanted == kept) {
                return false
            }
            kept = wanted
        }
        changed()
        return request(ClipboardAction.RETENTION, 0L, "", wanted)
    }

    private fun request(action: ClipboardAction, id: Long, text: String = "", keptAt: Int = 0): Boolean {
        val message = Messages.ClipboardHistoryChange()
        var post: ((Messages.ClipboardHistoryChange) -> Unit)? = null
        synchronized(lock) {
            post = send
            if (post == null) {
                return false
            }
            message.change = next++
            message.action = action
            message.id = id
            message.text = text
            message.retention = keptAt.coerceIn(MIN_RETENTION, MAX_RETENTION)
        }
        post?.invoke(message)
        return true
    }

    private fun changed() {
        listeners.forEach { it.changed() }
    }

    companion object {
        const val MIN_RETENTION = Constants.MIN_CLIPBOARD_RETENTION
        const val MAX_RETENTION = Constants.MAX_CLIPBOARD_RETENTION
        const val DEFAULT_RETENTION = Constants.DEFAULT_CLIPBOARD_RETENTION

        @Volatile
        private var shared: ClipboardList? = null

        fun of(): ClipboardList = shared ?: synchronized(this) {
            shared ?: ClipboardList().also { shared = it }
        }
    }
}
