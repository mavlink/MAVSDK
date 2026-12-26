package io.mavsdk.kotlin

/** A binary MAVLink transport owned by the [Mavsdk] that opened it. */
interface RawConnection : AutoCloseable {
    /**
     * Supply an incoming chunk in wire order. A chunk can contain partial or multiple frames. The
     * caller may reuse the buffer after return. Empty chunks are ignored.
     *
     * @throws IllegalStateException if this connection or its owner has closed.
     */
    fun receive(bytes: ByteArray)

    /** Outgoing buffers dropped on queue overflow or callback failure, excluding transport loss. */
    val droppedPackets: Long

    /** Release the callback and raw connection. Safe to call more than once, even from onSend. */
    override fun close()
}
