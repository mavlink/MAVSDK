"""System test: Offboard Config with automatic_mode_switching disabled."""

import asyncio
import socket

from mavsdk import ComponentType, Configuration, ConnectionResult, Mavsdk
from mavsdk.asyncio import Mavsdk as AsyncMavsdk
from mavsdk.asyncio.plugins.offboard import (
    Config as AsyncOffboardConfig,
    OffboardAsync,
    VelocityBodyYawspeed as AsyncVelocityBodyYawspeed,
)
from mavsdk.plugins.offboard import (
    Config as OffboardConfig,
    Offboard,
    OffboardResult,
    VelocityBodyYawspeed,
)

DISCOVERY_TIMEOUT_S = 10.0


def _free_udp_port() -> int:
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def test_offboard_config_sync():
    port = _free_udp_port()
    groundstation = Mavsdk(
        Configuration.create_with_component_type(ComponentType.GROUND_STATION)
    )
    autopilot = Mavsdk(
        Configuration.create_with_component_type(ComponentType.AUTOPILOT)
    )
    # Force autopilot heartbeat emission so the ground station discovers it.
    autopilot.server_component()
    try:
        assert (
            groundstation.add_any_connection(f"udpin://127.0.0.1:{port}")
            == ConnectionResult.SUCCESS
        )
        assert (
            autopilot.add_any_connection(f"udpout://127.0.0.1:{port}")
            == ConnectionResult.SUCCESS
        )
        system = groundstation.first_autopilot(DISCOVERY_TIMEOUT_S)
        assert system is not None

        offboard = Offboard(system)
        assert offboard.get_config().automatic_mode_switching is True

        assert (
            offboard.set_config(OffboardConfig(automatic_mode_switching=False))
            == OffboardResult.SUCCESS
        )
        assert offboard.get_config().automatic_mode_switching is False

        assert (
            offboard.set_velocity_body(VelocityBodyYawspeed(0.0, 0.0, 0.0, 0.0))
            == OffboardResult.SUCCESS
        )
        assert offboard.is_active() is True
        assert offboard.start() == OffboardResult.SUCCESS
        assert offboard.stop() == OffboardResult.SUCCESS
        assert offboard.is_active() is False
    finally:
        groundstation.destroy()
        autopilot.destroy()


def test_offboard_config_asyncio():
    async def _run():
        port = _free_udp_port()
        autopilot = Mavsdk(
            Configuration.create_with_component_type(ComponentType.AUTOPILOT)
        )
        autopilot.server_component()
        try:
            async with AsyncMavsdk(
                Configuration.create_with_component_type(ComponentType.GROUND_STATION)
            ) as groundstation:
                await groundstation.add_any_connection(f"udpin://127.0.0.1:{port}")
                assert (
                    autopilot.add_any_connection(f"udpout://127.0.0.1:{port}")
                    == ConnectionResult.SUCCESS
                )
                system = await groundstation.first_autopilot(DISCOVERY_TIMEOUT_S)
                assert system is not None

                offboard = OffboardAsync(system)
                cfg = await offboard.get_config()
                assert cfg.automatic_mode_switching is True

                await offboard.set_config(
                    AsyncOffboardConfig(automatic_mode_switching=False)
                )
                assert (await offboard.get_config()).automatic_mode_switching is False

                await offboard.set_velocity_body(
                    AsyncVelocityBodyYawspeed(0.0, 0.0, 0.0, 0.0)
                )
                assert await offboard.is_active() is True
                await offboard.start()
                await offboard.stop()
                assert await offboard.is_active() is False
        finally:
            autopilot.destroy()

    asyncio.run(_run())
