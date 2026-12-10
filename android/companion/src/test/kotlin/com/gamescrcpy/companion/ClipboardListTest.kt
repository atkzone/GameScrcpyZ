package com.gamescrcpy.companion

import com.gamescrcpy.protocol.Enums.ClipboardAction
import com.gamescrcpy.protocol.Messages
import org.junit.jupiter.api.Assertions.assertEquals
import org.junit.jupiter.api.Assertions.assertFalse
import org.junit.jupiter.api.Assertions.assertTrue
import org.junit.jupiter.api.DisplayName
import org.junit.jupiter.api.Test

class ClipboardListTest {
    private val list = ClipboardList()
    private val sent = ArrayList<Messages.ClipboardHistoryChange>()

    private fun connected(): ClipboardList {
        list.connect("pc") { sent += it }
        return list
    }

    private fun snapshot(retention: Int, entries: List<Pair<Long, String>>): Messages.ClipboardHistory =
        Messages.ClipboardHistory().also { message ->
            message.change = 1
            message.retention = retention
            for ((id, text) in entries) {
                message.entries.add(Messages.ClipboardEntry().also {
                    it.id = id
                    it.text = text
                })
            }
        }

    @Test
    @DisplayName("the list shown here is the one the computer sent, newest first")
    fun theListIsTheOneTheComputerSent() {
        connected()
        list.snapshot(snapshot(20, listOf(7L to "newest", 6L to "older")))
        assertEquals(listOf(ClipboardLine(7, "newest"), ClipboardLine(6, "older")), list.entries)
        assertEquals(20, list.retention)
    }

    @Test
    @DisplayName("what the user does with an entry goes back as a numbered request")
    fun everyActionIsARequestToTheComputer() {
        connected()
        assertTrue(list.pasted(7))
        assertTrue(list.edited(7, "rewritten"))
        assertTrue(list.deleted(6))
        assertTrue(list.cleared())
        assertEquals(
            listOf(ClipboardAction.PASTE, ClipboardAction.EDIT, ClipboardAction.DELETE, ClipboardAction.CLEAR),
            sent.map { it.action },
        )
        assertEquals(listOf(7L, 7L, 6L, 0L), sent.map { it.id })
        assertEquals("rewritten", sent[1].text)
        // Every request carries a number of its own, and none of them is 0.
        assertEquals(sent.size, sent.map { it.change }.toSet().size)
        assertFalse(sent.any { it.change == 0L })
    }

    @Test
    @DisplayName("changing how many entries are kept asks the computer and shows the number at once")
    fun keepingFewerEntriesIsAskedAndShownAtOnce() {
        connected()
        assertTrue(list.keep(8))
        assertEquals(8, list.retention)
        assertEquals(ClipboardAction.RETENTION, sent.single().action)
        assertEquals(8, sent.single().retention)

        // A count outside what the computer accepts is brought into range instead of sent as it is.
        assertTrue(list.keep(500))
        assertEquals(ClipboardList.MAX_RETENTION, sent.last().retention)
        assertFalse(list.keep(ClipboardList.MAX_RETENTION))
    }

    @Test
    @DisplayName("without the computer nothing is sent and the list stays as it was")
    fun nothingIsSentWithoutTheComputer() {
        list.snapshot(snapshot(20, listOf(1L to "kept")))
        assertFalse(list.connected)
        assertFalse(list.pasted(1))
        assertFalse(list.cleared())
        assertTrue(sent.isEmpty())
        assertEquals(listOf(ClipboardLine(1, "kept")), list.entries)
    }

    @Test
    @DisplayName("the list is cut to the number the computer says it keeps")
    fun theListIsCutToWhatIsKept() {
        connected()
        list.snapshot(snapshot(5, (1L..9L).map { it to "entry $it" }))
        assertEquals(5, list.entries.size)
        assertEquals(ClipboardLine(1, "entry 1"), list.entries.first())
    }
}
