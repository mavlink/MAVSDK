package io.mavsdk.kotlin

import kotlinx.coroutines.flow.Flow

/**
 * Main MAVSDK class for connecting to and managing MAVLink systems
 *
 * Example usage:
 * ```kotlin
 * runBlocking {
 *     Mavsdk(ComponentType.GROUND_STATION).use { mavsdk ->
 *         mavsdk.addAnyConnection("udp://:14540")
 *             .onSuccess { println("Connected!") }
 *             .onFailure { error -> println("Connection failed: $error") }
 *
 *         val system = mavsdk.firstAutopilot() ?: return@use
 *         system.action.arm()
 *     }
 * }
 * ```
 *
 * Plugin accessors such as `system.action` come from [SystemPlugins]; only the plugin type itself
 * (`io.mavsdk.kotlin.plugins.action.Action`) needs importing, and then only when you name it.
 */
expect class Mavsdk(configuration: Configuration) : AutoCloseable {
    /** Get MAVSDK version string */
    fun version(): String

    /**
     * Add a connection
     *
     * @param connectionUrl Connection URL (e.g., "udp://:14540", "serial:///dev/ttyUSB0:57600")
     * @return Result with ConnectionResult
     */
    fun addAnyConnection(connectionUrl: String): Result<Unit>

    /**
     * Add a connection and get handle
     *
     * @param connectionUrl Connection URL
     * @return Result with connection handle
     */
    fun addAnyConnectionWithHandle(connectionUrl: String): Result<Long>

    /**
     * Remove a connection
     *
     * Does nothing for a handle that was already removed, so that the connection handle is released
     * exactly once.
     *
     * @param handle Connection handle from addAnyConnectionWithHandle
     */
    fun removeConnection(handle: Long)

    /**
     * Open the single raw:// transport for this instance. Do not add raw:// separately.
     *
     * [onSend] receives independent binary buffers in order on a background dispatcher. Hand them
     * off promptly to the transport. At most 64 buffers are queued. If the queue is full the newest
     * buffer is dropped. A thrown Exception drops that buffer and delivery continues. Closing the
     * connection or this instance discards pending buffers. An in-progress callback may finish
     * after close returns.
     *
     * @throws IllegalStateException if closed or already opened through this API.
     * @throws MavsdkError.ConnectionError if the native connection cannot be added.
     */
    fun openRawConnection(onSend: (ByteArray) -> Unit): RawConnection

    /** Get number of discovered systems */
    fun systemCount(): Int

    /** Get all discovered systems */
    fun getSystems(): List<System>

    /**
     * Wait for and return first autopilot system
     *
     * @param timeoutSeconds Timeout in seconds (default: 3.0)
     * @return First autopilot system, or null if timeout
     */
    fun firstAutopilot(timeoutSeconds: Double = 3.0): System?

    /**
     * Enable MAVLink 2 message signing
     *
     * All outgoing MAVLink 2 messages get signed, and incoming messages without a valid signature
     * are dropped. Applies to all connections.
     *
     * @param secretKey The 32 byte secret key shared with the other systems
     */
    fun enableSigning(secretKey: ByteArray)

    /** Disable MAVLink 2 message signing */
    fun disableSigning()

    /** Whether MAVLink 2 message signing is enabled */
    fun isSigningEnabled(): Boolean

    /**
     * Subscribe to new system discoveries
     *
     * @return Flow emitting newly discovered systems
     */
    fun subscribeOnNewSystem(): Flow<System>

    /**
     * Get the server component used by server-side plugins.
     *
     * @param instance Zero-based component instance number
     */
    fun serverComponent(instance: Int = 0): ServerComponent

    override fun close()
}
