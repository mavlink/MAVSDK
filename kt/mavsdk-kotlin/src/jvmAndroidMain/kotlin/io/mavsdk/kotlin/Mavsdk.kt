package io.mavsdk.kotlin

import io.mavsdk.jni.NativeMavsdk
import io.mavsdk.jni.NativeSystem
import java.util.concurrent.atomic.AtomicLong
import java.util.concurrent.locks.ReentrantReadWriteLock
import kotlin.concurrent.read
import kotlin.concurrent.write
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.channels.awaitClose
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.callbackFlow
import kotlinx.coroutines.launch

actual class Mavsdk actual constructor(configuration: Configuration) : AutoCloseable {

    private val handle: Long = NativeMavsdk.create(configuration.getHandle())

    // The lifecycle and cache locks have distinct jobs.
    //
    // `lifecycle` keeps the native handle alive for the duration of a call: every
    // operation takes the read lock, close() takes the write lock. Because acquiring
    // the write lock waits for in-flight readers, no native call can be running when
    // `destroyed` flips -- that is what makes use-after-free impossible.
    //
    // `cacheLock` guards only the maps below, and is never held across a native call.
    //
    // Readers must not exclude each other. MAVSDK dispatches every user callback on a
    // single thread (MavsdkImpl::process_user_callbacks_thread), and first_autopilot()
    // waits on a promise that its own on-new-system callback fulfils. If a blocking
    // call like firstAutopilot() held an exclusive lock, the subscribeOnNewSystem()
    // callback would block that one dispatch thread, first_autopilot()'s callback
    // would never run, and it would spin until its timeout and return null.
    private val lifecycle = ReentrantReadWriteLock()
    private val cacheLock = Any()
    private val systems = linkedMapOf<Int, System>()
    private val serverComponents = linkedMapOf<Int, ServerComponent>()
    private val subscriptions = linkedSetOf<Long>()
    // Connection handles handed out by addAnyConnectionWithHandle(). The C wrapper
    // allocates one per call and removeConnection() is the only thing that frees it,
    // so they are tracked here: removing one twice must not free it twice, and
    // close() has to release the ones the caller kept.
    private val connections = linkedSetOf<Long>()
    // Native raw input looks up a borrowed connection pointer. Keep it alive through receive()
    // and serialize creation with raw:// URLs passed through the generic connection APIs.
    private val rawLock = Any()
    private var rawConnection: RawTransport? = null
    @Volatile private var destroyed = false

    actual fun version(): String = withOpen { NativeMavsdk.version(handle) }

    actual fun addAnyConnection(connectionUrl: String): Result<Unit> =
        addingConnection(connectionUrl) {
            val result = NativeMavsdk.addAnyConnection(handle, connectionUrl)
            if (result == ConnectionResult.SUCCESS.value) {
                Result.success(Unit)
            } else {
                Result.failure(MavsdkError.ConnectionError(ConnectionResult.fromValue(result)))
            }
        }

    actual fun addAnyConnectionWithHandle(connectionUrl: String): Result<Long> =
        addingConnection(connectionUrl) {
            addNativeConnection(connectionUrl).onSuccess {
                synchronized(cacheLock) { connections.add(it) }
            }
        }

    private inline fun <T> addingConnection(url: String, action: () -> T): T = withOpen {
        if (url == RAW_URL) synchronized(rawLock, action) else action()
    }

    private fun addNativeConnection(connectionUrl: String): Result<Long> {
        val nativeResult = NativeMavsdk.addAnyConnectionWithHandle(handle, connectionUrl)
        val resultCode = nativeResult[0].toInt()
        val connectionHandle = nativeResult[1]

        return if (resultCode == ConnectionResult.SUCCESS.value) {
            Result.success(connectionHandle)
        } else {
            // Allocated whether or not the connection came up, and there is no handle
            // to hand back for a failure, so it goes straight back. Removing a
            // connection that was never added is a no-op, which leaves just the free.
            NativeMavsdk.removeConnection(handle, connectionHandle)
            Result.failure(MavsdkError.ConnectionError(ConnectionResult.fromValue(resultCode)))
        }
    }

    actual fun removeConnection(handle: Long) = withOpen {
        if (synchronized(cacheLock) { connections.remove(handle) }) {
            NativeMavsdk.removeConnection(this.handle, handle)
        }
    }

    actual fun openRawConnection(onSend: (ByteArray) -> Unit): RawConnection = withOpen {
        synchronized(rawLock) {
            check(rawConnection == null) { "A raw connection is already open" }
            val transport = RawTransport()
            try {
                transport.start(onSend)
                rawConnection = transport
                transport
            } catch (error: Throwable) {
                try {
                    transport.release()
                } catch (cleanup: Throwable) {
                    error.addSuppressed(cleanup)
                }
                throw error
            }
        }
    }

    private inner class RawTransport : RawConnection {
        private val outgoing = Channel<ByteArray>(capacity = 64)
        private val dropped = AtomicLong()
        private var subscription = 0L
        private var connection = 0L
        private var sender: Job? = null

        override val droppedPackets: Long
            get() = dropped.get()

        fun start(onSend: (ByteArray) -> Unit) {
            // Subscribe before add_connection schedules the first heartbeat. The native IO
            // thread can hold MAVSDK locks, so never run user code or wait for space here.
            subscription =
                NativeMavsdk.subscribeRawBytesToBeSent(handle) { bytes ->
                    val result = outgoing.trySend(bytes)
                    if (result.isFailure && !result.isClosed) dropped.incrementAndGet()
                }
            check(subscription != 0L) { "Could not subscribe to outgoing raw bytes" }
            connection = addNativeConnection(RAW_URL).getOrThrow()
            sender =
                CoroutineScope(Dispatchers.IO).launch {
                    for (bytes in outgoing) {
                        try {
                            onSend(bytes)
                        } catch (_: Exception) {
                            dropped.incrementAndGet()
                        }
                    }
                }
        }

        override fun receive(bytes: ByteArray) = withOpen {
            synchronized(rawLock) {
                check(rawConnection === this) { "Raw connection is closed" }
                if (bytes.isNotEmpty()) NativeMavsdk.passReceivedRawBytes(handle, bytes)
            }
        }

        override fun close() = withOpenOrIgnore {
            synchronized(rawLock) {
                if (rawConnection === this) {
                    rawConnection = null
                    release()
                }
            }
        }

        // Called once by the owner, the connection, or startup rollback. Never join a callback:
        // it may itself be closing the owner or waiting to feed bytes back through receive().
        fun release() {
            sender?.cancel()
            outgoing.cancel()
            try {
                if (subscription != 0L) {
                    NativeMavsdk.unsubscribeRawBytesToBeSent(handle, subscription)
                }
            } finally {
                if (connection != 0L) NativeMavsdk.removeConnection(handle, connection)
            }
        }
    }

    actual fun systemCount(): Int = withOpen { NativeMavsdk.systemCount(handle) }

    actual fun getSystems(): List<System> = withOpen {
        NativeMavsdk.getSystems(handle).map(::adoptSystem)
    }

    actual fun firstAutopilot(timeoutSeconds: Double): System? = withOpen {
        NativeMavsdk.firstAutopilot(handle, timeoutSeconds).takeIf { it != 0L }?.let(::adoptSystem)
    }

    actual fun enableSigning(secretKey: ByteArray) = withOpen {
        require(secretKey.size == SIGNING_KEY_LENGTH) {
            "Signing key must be $SIGNING_KEY_LENGTH bytes, not ${secretKey.size}"
        }
        NativeMavsdk.enableSigning(handle, secretKey)
    }

    actual fun disableSigning() = withOpen { NativeMavsdk.disableSigning(handle) }

    actual fun isSigningEnabled(): Boolean = withOpen { NativeMavsdk.isSigningEnabled(handle) }

    actual fun serverComponent(instance: Int): ServerComponent = withOpen {
        synchronized(cacheLock) {
            serverComponents.getOrPut(instance) {
                val componentHandle = NativeMavsdk.serverComponentHandle(handle, instance)
                check(componentHandle != 0L) {
                    "MAVSDK returned no server component for instance $instance"
                }
                ServerComponent(componentHandle)
            }
        }
    }

    actual fun subscribeOnNewSystem(): Flow<System> = callbackFlow {
        val subHandle = withOpen {
            NativeMavsdk.subscribeOnNewSystem(
                    handle,
                    // Runs on MAVSDK's single user-callback thread. getSystems() takes
                    // the read lock, so it must never contend with another operation
                    // holding an exclusive lock -- see the note on `lifecycle`.
                    NativeMavsdk.NewSystemCallback {
                        if (!destroyed) getSystems().lastOrNull()?.let { trySend(it) }
                    },
                )
                .also { synchronized(cacheLock) { subscriptions.add(it) } }
        }
        awaitClose {
            // Claiming the subscription under the read lock is what keeps it to one
            // caller: close() drains the same set under the write lock, so either it
            // has not started yet, or it already unsubscribed this one and the claim
            // below fails. Taking the handle out of the set first and then finding the
            // instance closed would strand the native subscription, unsubscribed by
            // nobody.
            withOpenOrIgnore {
                if (synchronized(cacheLock) { subscriptions.remove(subHandle) }) {
                    NativeMavsdk.unsubscribeOnNewSystem(handle, subHandle)
                }
            }
        }
    }

    actual override fun close() {
        // The write lock waits for every in-flight operation to finish, so once
        // `destroyed` is set no native call can still be running against `handle`.
        val actions = lifecycle.write {
            if (destroyed) return
            destroyed = true
            val raw = rawConnection
            rawConnection = null
            synchronized(cacheLock) {
                val subscriptionActions =
                    subscriptions.toList().asReversed().map {
                        { NativeMavsdk.unsubscribeOnNewSystem(handle, it) }
                    }
                val componentActions =
                    serverComponents.values.toList().asReversed().map { { it.close() } }
                val systemActions = systems.values.toList().asReversed().map { { it.close() } }
                // Allocated by the C wrapper and only freed by removeConnection(), which
                // also stops the connection -- no loss right before destroy().
                val connectionActions =
                    connections.toList().asReversed().map {
                        { NativeMavsdk.removeConnection(handle, it) }
                    }
                subscriptions.clear()
                serverComponents.clear()
                systems.clear()
                connections.clear()
                listOf<() -> Unit>({ raw?.release() }) +
                    subscriptionActions +
                    componentActions +
                    systemActions +
                    connectionActions +
                    {
                        NativeMavsdk.destroy(handle)
                    }
            }
        }
        // Run the teardown outside both locks: `destroyed` is already set, so every
        // other entry point fails fast rather than racing us.
        closeAll(actions)
    }

    // Only ever called from inside withOpen, so the read lock is already held and the
    // handle cannot be destroyed underneath us.
    private fun adoptSystem(systemHandle: Long): System {
        val systemId = NativeSystem.getSystemId(systemHandle)
        return synchronized(cacheLock) {
            // mavsdk_get_systems hands out a fresh shared_ptr per call, so a handle for
            // a system we already wrap is a duplicate reference that has to be released.
            systems[systemId]?.also { NativeSystem.destroy(systemHandle) }
                ?: System(systemHandle, systemId).also { systems[systemId] = it }
        }
    }

    /** Runs [action] under the read lock, failing fast if this instance is closed. */
    private inline fun <Value> withOpen(action: () -> Value): Value = lifecycle.read {
        check(!destroyed) { "Mavsdk is closed" }
        action()
    }

    /** Runs [action] under the read lock, skipping it entirely if already closed. */
    private inline fun withOpenOrIgnore(action: () -> Unit) {
        lifecycle.read { if (!destroyed) action() }
    }

    internal fun getHandle(): Long = handle

    companion object {
        private const val RAW_URL = "raw://"
        private const val SIGNING_KEY_LENGTH = 32

        init {
            NativeLibraryLoader.loadLibrary()
        }
    }
}
