package io.mavsdk.kotlin

import java.util.concurrent.CountDownLatch
import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit.SECONDS
import java.util.concurrent.atomic.AtomicReference
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertNotNull
import kotlin.test.assertTrue

class RawConnectionTest {
    @Test
    fun `two raw transports exchange heartbeat bytes without sockets`() {
        Mavsdk(ComponentType.AUTOPILOT).use { air ->
            Mavsdk(ComponentType.GROUND_STATION).use { ground ->
                val peer = AtomicReference<RawConnection>()
                val fromGround = CountDownLatch(1)
                val groundLink =
                    ground.openRawConnection { bytes ->
                        peer.get()?.let {
                            it.receive(bytes)
                            fromGround.countDown()
                        }
                    }
                val airLink =
                    air.openRawConnection { bytes ->
                        // Exercise split frames and immediate reuse of both input buffers.
                        val header = bytes.copyOfRange(0, 1)
                        val rest = bytes.copyOfRange(1, bytes.size)
                        groundLink.receive(header)
                        header.fill(0)
                        groundLink.receive(rest)
                        rest.fill(0)
                    }
                peer.set(airLink)
                assertNotNull(ground.firstAutopilot(timeoutSeconds = 8.0))
                assertTrue(fromGround.await(5, SECONDS))
                assertEquals(0L, airLink.droppedPackets)
                assertEquals(0L, groundLink.droppedPackets)
                peer.set(null)
                airLink.close()
                groundLink.close()
            }
        }
    }

    @Test
    fun `closing an old link cannot close or feed its replacement`() {
        Mavsdk(ComponentType.GROUND_STATION).use { sdk ->
            val old = sdk.openRawConnection {}
            assertFailsWith<IllegalStateException> { sdk.openRawConnection {} }
            assertTrue(sdk.addAnyConnectionWithHandle("raw://").isFailure)
            old.close()
            val heartbeat = CountDownLatch(1)
            val current = sdk.openRawConnection { heartbeat.countDown() }
            old.close()
            assertFailsWith<IllegalStateException> { old.receive(byteArrayOf(1)) }
            current.receive(byteArrayOf())
            assertTrue(heartbeat.await(5, SECONDS))
            sdk.close()
            current.close()
            assertFailsWith<IllegalStateException> { current.receive(byteArrayOf()) }
            assertFailsWith<IllegalStateException> { sdk.openRawConnection {} }
        }
    }

    @Test
    fun `a native open failure releases its subscription and allows retry`() {
        Mavsdk(ComponentType.GROUND_STATION).use { sdk ->
            val handle = sdk.addAnyConnectionWithHandle("raw://").getOrThrow()
            assertFailsWith<MavsdkError.ConnectionError> { sdk.openRawConnection {} }
            sdk.removeConnection(handle)
            val heartbeat = CountDownLatch(1)
            sdk.openRawConnection { heartbeat.countDown() }.use {
                assertTrue(heartbeat.await(5, SECONDS))
            }
        }
    }

    @Test
    fun `receive can race connection and owner teardown`() {
        val workers = Executors.newFixedThreadPool(3)
        try {
            Mavsdk(ComponentType.GROUND_STATION).use { sdk ->
                val link = sdk.openRawConnection {}
                val started = CountDownLatch(1)
                val input =
                    workers.submit {
                        link.receive(byteArrayOf(0))
                        started.countDown()
                        repeat(500) {
                            try {
                                link.receive(byteArrayOf(0))
                            } catch (_: IllegalStateException) {
                                return@submit
                            }
                        }
                    }
                assertTrue(started.await(3, SECONDS))
                val closing = workers.submit { link.close() }
                val destroying = workers.submit { sdk.close() }
                listOf(input, closing, destroying).forEach { it.get(5, SECONDS) }
                assertFailsWith<IllegalStateException> { link.receive(byteArrayOf(0)) }
            }
        } finally {
            workers.shutdownNow()
        }
    }

    @Test
    fun `a failing sender can recover and close from its own callback`() {
        Mavsdk(ComponentType.GROUND_STATION).use { sdk ->
            val opened = CountDownLatch(1)
            val closed = CountDownLatch(1)
            lateinit var link: RawConnection
            var first = true
            link =
                sdk.openRawConnection {
                    if (first) {
                        first = false
                        error("Test transport failure")
                    }
                    opened.await()
                    link.close()
                    closed.countDown()
                }
            opened.countDown()
            assertTrue(closed.await(6, SECONDS))
            assertEquals(1L, link.droppedPackets)
            assertFailsWith<IllegalStateException> { link.receive(byteArrayOf(1)) }
        }
    }
}
