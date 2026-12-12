"""Read-only version selection and update-envelope tests; no real BLE."""
import asyncio
import json
import struct
import types
import unittest
from unittest.mock import AsyncMock, Mock, patch
from server import Dashboard, read_device_info, update_request, json_packets, selected_protocol

class ProbeTests(unittest.IsolatedAsyncioTestCase):
    def client(self, firmware="7.1.503", model="RIOT Plus"):
        values={"2a24":model,"2a26":firmware,"2a27":"8.0.1"}
        client=Mock()
        client.read_gatt_char=AsyncMock(side_effect=lambda uuid:values[uuid[4:8]].encode()+b"\0")
        client.write_gatt_char=AsyncMock()
        return client

    async def test_read_only_supported_and_unknown_versions(self):
        for firmware,protocol in [("7.1.503","state_rf"),("7.1.645","wsup"),("7.1.600","unsupported")]:
            client=self.client(firmware)
            info=await read_device_info(client,"second")
            self.assertEqual(info["protocol"],protocol)
            self.assertEqual(info["supported"],protocol!="unsupported")
            client.write_gatt_char.assert_not_called()
        self.assertFalse((await read_device_info(self.client(model="Other"),"second"))["supported"])

    async def test_route_follows_model_and_version_for_every_completed_install(self):
        proven = [("RIOT Plus", "7.1.503", "state_rf"), ("RIOT Plus", "7.1.645", "wsup"),
                  ("RIOT Plus", "7.1.649", "wsup"), ("RIOT Plus", "7.1.650", "wsup"), ("RIOT", "7.1.650", "wsup"),
                  ("Rest Baby", "11.1.650", "wsup"), ("RestBaby", "11.1.650", "wsup"),
                  ("restBaby", "11.1.650", "wsup")]
        for model, firmware, protocol in proven:
            with self.subTest(model=model, firmware=firmware):
                info = await read_device_info(self.client(firmware, model), "second")
                self.assertEqual((info["protocol"], info["supported"], info["reason"]), (protocol, True, None))
        for model, firmware, words in [("RIOT", "7.1.503", "choose a route by hand"),
                                       ("RIOT", "7.1.345", "Hatch's app"), ("RIOT Plus", "7.1.345", "Hatch's app"),
                                       ("Rest Baby", "11.1.345", "11.1.503"),
                                       ("Rest Baby", "11.1.660", "choose a route by hand"),
                                       ("RIOT Plus", "7.1.651", "choose a route by hand"),
                                       ("RIOT Plus", "X.711.649-dirty", "choose a route by hand"),
                                       ("Other", "7.1.650", "Unknown model")]:
            with self.subTest(model=model, firmware=firmware):
                info = await read_device_info(self.client(firmware, model), "second")
                self.assertEqual((info["protocol"], info["supported"]), ("unsupported", False))
                self.assertIn(words, info["reason"])
                with self.assertRaisesRegex(ValueError, words):
                    selected_protocol(info, {})
                self.assertEqual(selected_protocol(info, {"protocol": "wsup"}), "wsup")

    async def test_probe_no_lease_no_update_and_failure_clears_old_probe(self):
        client=self.client()
        context=Mock()
        context.__aenter__=AsyncMock(return_value=client)
        context.__aexit__=AsyncMock(return_value=False)
        app=Dashboard({},"192.0.2.1",8000)
        with patch.dict("sys.modules",{"bleak":types.SimpleNamespace(BleakClient=Mock(return_value=context))}):
            await app.probe({"address":"second"})
        self.assertEqual(app.device_info["protocol"],"state_rf")
        self.assertIsNone(app.lease)
        client.write_gatt_char.assert_not_called()

class VerdictTests(unittest.TestCase):
    def test_what_the_page_is_told_for_each_kind_of_hatch(self):
        from stock_protocol import describe
        for model, firmware, verdict, suggested in [
                ("RIOT Plus", "7.1.650", "ready", "wsup"), ("RIOT Plus", "7.1.503", "ready", "state_rf"),
                ("RIOT", "7.1.650", "ready", "wsup"), ("RIOT", "11.1.650", "untested", "wsup"),
                ("Rest Baby", "11.1.650", "ready", "wsup"), ("RestBaby", "11.1.650", "ready", "wsup"),
                ("restBaby", "11.1.650", "ready", "wsup"), ("Rest Baby", "11.1.345", "too_old", None),
                ("Rest Baby", "11.1.600", "untested", "state_rf"), ("Rest Baby", "11.1.660", "untested", "wsup"),
                ("RIOT Plus", "7.1.345", "too_old", None),
                ("RIOT", "7.1.345", "too_old", None), ("RIOT Plus", "7.1.651", "untested", "wsup"),
                ("RIOT Plus", "7.1.600", "untested", "state_rf"), ("RIOT", "7.1.503", "untested", "state_rf"),
                ("RIOT Plus", "X.711.649-dirty", "untested", "wsup"), ("Other", "7.1.650", "unknown_model", None)]:
            with self.subTest(model=model, firmware=firmware):
                info = describe(model, firmware)
                self.assertEqual((info["verdict"], info["suggested"]), (verdict, suggested))
                self.assertEqual(info["supported"], verdict == "ready")


class ScanTests(unittest.IsolatedAsyncioTestCase):
    async def test_scan_includes_hatch_baby_and_inspects_missing_service_uuid(self):
        import server
        from stock_protocol import SERVICE

        discovered = {
            "02:00:00:12:34:56": (
                types.SimpleNamespace(address="02:00:00:12:34:56", name="Rest Baby123456"),
                types.SimpleNamespace(local_name="Rest Baby123456", rssi=-52, service_uuids=[]),
            ),
            "24:DC:C3:12:34:58": (
                types.SimpleNamespace(address="24:DC:C3:12:34:58", name="RIOT Plus123458"),
                types.SimpleNamespace(local_name="RIOT Plus123458", rssi=-64, service_uuids=[SERVICE.upper()]),
            ),
            "AA:BB:CC:DD:EE:FF": (
                types.SimpleNamespace(address="AA:BB:CC:DD:EE:FF", name="Unrelated Device"),
                types.SimpleNamespace(local_name="Unrelated Device", rssi=-40, service_uuids=[]),
            ),
        }

        class FakeScanner:
            def __init__(self, detection_callback=None, **_kw):
                self.detection_callback = detection_callback
                self.discovered_devices_and_advertisement_data = discovered

            async def __aenter__(self):
                if self.detection_callback:
                    for dev, ad in discovered.values():
                        self.detection_callback(dev, ad)
                return self

            async def __aexit__(self, *args):
                return False

        probed_targets = []

        class FakeServices:
            def __init__(self, target_address):
                self.target_address = target_address

            def __iter__(self):
                return iter([types.SimpleNamespace(uuid=SERVICE)])

            def get_service(self, uuid):
                return object() if self.target_address == "02:00:00:12:34:56" and uuid == SERVICE else None

        def make_client(target, timeout=10):
            probed_targets.append(target)
            client = Mock()
            client.services = FakeServices(getattr(target, "address", target))
            context = Mock()
            context.__aenter__ = AsyncMock(return_value=client)
            context.__aexit__ = AsyncMock(return_value=False)
            return context

        fake_bleak = types.SimpleNamespace(
            BleakScanner=FakeScanner,
            BleakClient=make_client,
        )
        app = Dashboard({}, "192.0.2.1", 8000)
        with patch.object(server, "SCAN_SECONDS", 0.2), patch.object(server, "SCAN_SETTLE_SECONDS", 0.01), \
                patch.dict("sys.modules", {"bleak": fake_bleak}):
            await app.scan()

        self.assertEqual(probed_targets, [discovered["02:00:00:12:34:56"][0]])
        self.assertEqual(
            [(d["address"], d["name"], d["wsup_service"]) for d in app.devices],
            [
                ("02:00:00:12:34:56", "Rest Baby123456", True),
                ("24:DC:C3:12:34:58", "RIOT Plus123458", True),
            ],
        )

    async def test_scan_falls_back_to_address_on_timeout_and_marks_inspect_failed(self):
        import server
        discovered = {
            "02:00:00:12:34:56": (
                types.SimpleNamespace(address="02:00:00:12:34:56", name="Rest Baby123456"),
                types.SimpleNamespace(local_name="Rest Baby123456", rssi=-52, service_uuids=[]),
            ),
        }

        class FakeScanner:
            find_device_by_address = AsyncMock(return_value="resolved-ble-device")

            def __init__(self, detection_callback=None, **_kw):
                self.detection_callback = detection_callback
                self.discovered_devices_and_advertisement_data = discovered

            async def __aenter__(self):
                if self.detection_callback:
                    for dev, ad in discovered.values():
                        self.detection_callback(dev, ad)
                return self

            async def __aexit__(self, *args):
                return False

        probed_targets = []

        def failing_client(target, timeout=15):
            probed_targets.append(target)
            context = Mock()
            context.__aenter__ = AsyncMock(side_effect=asyncio.TimeoutError())
            context.__aexit__ = AsyncMock(return_value=False)
            return context

        fake_bleak = types.SimpleNamespace(BleakScanner=FakeScanner, BleakClient=failing_client)
        app = Dashboard({}, "192.0.2.1", 8000)
        with patch.object(server, "SCAN_SECONDS", 0.2), patch.object(server, "SCAN_SETTLE_SECONDS", 0.01), \
                patch.object(server.sys, "platform", "linux"), \
                patch.dict("sys.modules", {"bleak": fake_bleak}):
            await app.scan()

        self.assertEqual(probed_targets, [discovered["02:00:00:12:34:56"][0], "resolved-ble-device"])
        self.assertTrue(app.devices[0]["inspect_failed"])
        self.assertFalse(app.devices[0]["wsup_service"])

    async def test_scan_ignores_disconnect_eoferror_after_reading_services(self):
        import server
        from stock_protocol import SERVICE

        discovered = {
            "02:00:00:12:34:56": (
                types.SimpleNamespace(address="02:00:00:12:34:56", name="Unnamed"),
                types.SimpleNamespace(local_name=None, rssi=-48, service_uuids=[], manufacturer_data={0x0434: b"IM"}),
            ),
        }

        class FakeScanner:
            def __init__(self, detection_callback=None, **_kw):
                self.detection_callback = detection_callback
                self.discovered_devices_and_advertisement_data = discovered

            async def __aenter__(self):
                if self.detection_callback:
                    for dev, ad in discovered.values():
                        self.detection_callback(dev, ad)
                return self

            async def __aexit__(self, *args):
                return False

        class FakeServices:
            def __iter__(self):
                return iter([types.SimpleNamespace(uuid=SERVICE)])

            def get_service(self, uuid):
                return object() if uuid == SERVICE else None

        def client_with_disconnect_eof(target, timeout=15):
            client = Mock()
            client.services = FakeServices()
            context = Mock()
            context.__aenter__ = AsyncMock(return_value=client)
            context.__aexit__ = AsyncMock(side_effect=EOFError())
            return context

        fake_bleak = types.SimpleNamespace(BleakScanner=FakeScanner, BleakClient=client_with_disconnect_eof)
        app = Dashboard({}, "192.0.2.1", 8000)
        with patch.object(server, "SCAN_SECONDS", 0.2), patch.object(server, "SCAN_SETTLE_SECONDS", 0.01), \
                patch.dict("sys.modules", {"bleak": fake_bleak}):
            await app.scan()

        self.assertEqual(len(app.devices), 1)
        self.assertTrue(app.devices[0]["wsup_service"])
        self.assertNotIn("inspect_failed", app.devices[0])


class InstallRecord(unittest.TestCase):
    def payload(self):
        payload = bytearray(80)
        payload[32:36] = struct.pack("<I", 0xABCD5432)
        return payload

    def test_start_records_the_route_and_replies_fill_it_in(self):
        app = Dashboard({}, "192.0.2.1", 8000)
        app.payloads["esphome"] = self.payload()
        app.images["esphome"] = {"sha256": "current", "bytes": 80}
        app.devices = [{"address": "second", "wsup_service": True}]
        app.device_info = {"address": "second", "protocol": "unsupported", "supported": False}
        with patch.object(app, "check_advertise_address"), patch("server.threading.Thread"):
            app.start("flash", {"address": "second", "image": "esphome", "confirm": True,
                                "image_sha256": "current", "protocol": "state_rf"})
        self.assertEqual(app.status()["install"]["route"], "state_rf")
        self.assertEqual(app.status()["install"]["stage"], "connecting")
        app.flash_reply({"result": "OK"})
        app.flash_reply({"iotStatus": {"status": "TIME_FETCH_PASS"}})
        install = app.status()["install"]
        self.assertEqual((install["answer"], install["time"], install["cloud"]), ("OK", True, False))
        app.flash_reply({"iotStatus": {"status": "SHADOW_CONNECT_PASS"}})
        self.assertTrue(app.status()["install"]["cloud"])

    def test_a_reply_with_no_install_under_way_changes_nothing(self):
        app = Dashboard({}, "192.0.2.1", 8000)
        app.flash_reply({"result": "OK"})
        self.assertIsNone(app.status()["install"])


class RequestTests(unittest.TestCase):
    def payload(self,version="2026.10.0"):
        payload=bytearray(80)
        payload[32:36]=struct.pack("<I",0xABCD5432)
        payload[48:48+len(version)]=version.encode()
        return payload

    def test_protocol_envelopes_and_packet_roundtrip(self):
        url="http://192.0.2.1:8000/fw/test.bin"
        self.assertEqual(update_request("wsup",url,self.payload()),"WSUP "+url)
        request=update_request("state_rf",url,self.payload())
        self.assertEqual(request,{"state":{"rF":{"v":"2026.10.0","i":True,"u":url}}})
        packets=json_packets(request,23)
        self.assertEqual(json.loads(b"".join(p[4:] for p in packets)),request)
        for protocol,url,payload in [("unsupported",url,self.payload()),("state_rf",url,self.payload("1234567890123")),("state_rf",url,bytes(80))]:
            with self.assertRaises(ValueError):
                update_request(protocol,url,payload)

    def test_manual_protocol_for_unknown_and_known_firmware(self):
        unknown = {"protocol": "unsupported"}
        with self.assertRaises(ValueError):
            selected_protocol(unknown, {})
        for protocol in ("wsup", "state_rf"):
            self.assertEqual(selected_protocol(unknown, {"protocol": protocol}), protocol)
            self.assertEqual(selected_protocol({"protocol": "wsup"}, {"protocol": protocol}), protocol)
        self.assertEqual(selected_protocol({"protocol": "state_rf"}, {}), "state_rf")
        with self.assertRaises(ValueError):
            selected_protocol(unknown, {"protocol": "guess"})

    def test_stale_image_confirmation_sends_nothing(self):
        app = Dashboard({}, "192.0.2.1", 8000)
        app.payloads["esphome"] = self.payload()
        app.images["esphome"] = {"sha256": "current", "bytes": 80}
        app.devices = [{"address": "second", "wsup_service": True}]
        app.device_info = {"address": "second", "protocol": "wsup"}
        with self.assertRaisesRegex(ValueError, "Image changed"):
            app.start("flash", {"address": "second", "image": "esphome", "confirm": True,
                                "image_sha256": "old"})
        self.assertFalse(app.busy)
        self.assertIsNone(app.lease)

    def test_flash_requires_matching_probe_and_protocol(self):
        app=Dashboard({},"192.0.2.1",8000)
        app.payloads={"esphome":self.payload()}
        app.devices=[{"address":"second","wsup_service":True}]
        for info in [None,{"address":"other","supported":True},{"address":"second","supported":False,"protocol":"unsupported"}]:
            app.device_info=info
            with self.assertRaises(ValueError):
                app.start("flash",{"address":"second","image":"esphome","confirm":True})
            self.assertFalse(app.busy)
            self.assertIsNone(app.lease)
