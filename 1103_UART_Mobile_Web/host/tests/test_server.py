import unittest
import threading
from datetime import datetime
from urllib.request import Request, urlopen

from host.server import (
    DeviceCache,
    SyncSession,
    make_date_packet,
    make_server,
    parse_line,
)


class ParserTests(unittest.TestCase):
    def test_valid_env(self):
        event = parse_line("ENV,12,14.2,58.0,OK\r\n")
        self.assertEqual(event["kind"], "env")
        self.assertEqual(event["sequence"], 12)
        self.assertAlmostEqual(event["temperature"], 14.2)
        self.assertAlmostEqual(event["humidity"], 58.0)

    def test_invalid_env_values_are_rejected(self):
        self.assertIsNone(parse_line("ENV,1,nan,50.0,OK"))
        self.assertIsNone(parse_line("ENV,256,20.0,50.0,OK"))
        self.assertIsNone(parse_line("ENV,1,20.0,50.0"))
        self.assertIsNone(parse_line("ENV,1,200.0,50.0,OK"))

    def test_other_messages(self):
        self.assertEqual(parse_line("ERR,DHT11,3")["error_code"], 3)
        self.assertEqual(parse_line("ACK,17")["count"], 17)
        self.assertEqual(parse_line("TIME,INVALID")["value"], "INVALID")
        self.assertEqual(parse_line("Hello World")["kind"], "startup")

    def test_date_packet_layout(self):
        packet = make_date_packet(datetime(2026, 12, 1, 15, 4, 5))
        self.assertEqual(packet, bytes((26, 12, 1, 2, 15, 4, 5)))


class CacheTests(unittest.TestCase):
    def test_error_preserves_last_valid_sample_and_age(self):
        cache = DeviceCache()
        cache.ingest("ENV,1,24.5,60.0,OK", now_mono=10.0)
        first_time = cache.last_valid_at
        cache.ingest("ERR,DHT11,3", now_mono=20.0)
        state = cache.snapshot(now_mono=20.0)
        self.assertEqual(state["sensor_status"], "ERR")
        self.assertEqual(state["dht_error"], 3)
        self.assertEqual(state["last_sample"]["temperature"], 24.5)
        self.assertEqual(state["last_valid_at"], first_time)
        self.assertEqual(state["age_seconds"], 10.0)
        self.assertTrue(state["stale"])

    def test_data_becomes_stale_after_seven_seconds(self):
        cache = DeviceCache()
        cache.ingest("ENV,1,24.5,60.0,OK", now_mono=10.0)
        self.assertFalse(cache.snapshot(now_mono=17.0)["stale"])
        self.assertTrue(cache.snapshot(now_mono=17.01)["stale"])

    def test_history_is_limited_to_180(self):
        cache = DeviceCache()
        for index in range(200):
            cache.ingest(
                f"ENV,{index & 0xFF},20.0,50.0,OK",
                now_mono=float(index),
            )
        state = cache.snapshot(now_mono=200.0)
        self.assertEqual(len(state["history"]), 180)


class SyncSessionTests(unittest.TestCase):
    def _ack(self, session, count, now=1.0):
        for _ in range(count):
            outgoing, outcome = session.handle("ack", None, now)
            self.assertEqual(outgoing, b"")
            self.assertIsNone(outcome)

    def _complete_probe(self, session, position, now=1.1):
        self._ack(session, position, now=1.0)
        outgoing, outcome = session.handle("time", "INVALID", now)
        if position == 7:
            return outgoing, outcome
        self.assertEqual(outgoing, b"")
        self.assertEqual(outcome["probe_position"], position)
        for _ in range(7 - position):
            outgoing, final_outcome = session.handle("ack", None, now + 0.01)
        self.assertIsNotNone(final_outcome)
        self.assertEqual(final_outcome["probe_position"], position)
        return outgoing, final_outcome

    def test_zero_offset_probe_then_actual_success(self):
        session = SyncSession()
        self.assertEqual(len(session.start(1.0)), 7)
        actual, outcome = self._complete_probe(session, 7)
        self.assertEqual(len(actual), 7)
        self.assertEqual(outcome["probe_position"], 7)
        self.assertEqual(session.phase, "actual")
        self._ack(session, 7, now=1.2)
        outgoing, result = session.handle("time", "OK", 1.3)
        self.assertEqual(outgoing, b"")
        self.assertTrue(result["success"])
        self.assertFalse(session.active)

    def test_one_pending_byte_is_cleaned_up(self):
        session = SyncSession()
        session.start(1.0)
        cleanup, outcome = self._complete_probe(session, 6)
        self.assertEqual(outcome["probe_position"], 6)
        self.assertEqual(cleanup, b"\xff" * 6)
        self._ack(session, 6, now=1.2)
        actual, outcome = session.handle("time", "INVALID", 1.3)
        self.assertEqual(len(actual), 7)
        self.assertTrue(outcome["cleanup_complete"])

    def test_initially_one_byte_pending_is_cleaned_up(self):
        session = SyncSession()
        session.start(1.0)
        cleanup, outcome = self._complete_probe(session, 1)
        self.assertEqual(outcome["probe_position"], 1)
        self.assertEqual(cleanup, b"\xff")
        self._ack(session, 1, now=1.2)
        actual, _ = session.handle("time", "INVALID", 1.3)
        self.assertEqual(len(actual), 7)

    def test_actual_invalid_is_failure(self):
        session = SyncSession()
        session.start(1.0)
        self._complete_probe(session, 7)
        self._ack(session, 7, now=1.2)
        _, result = session.handle("time", "INVALID", 1.3)
        self.assertTrue(result["done"])
        self.assertFalse(result["success"])

    def test_every_probe_position_reaches_real_date_packet(self):
        for position in range(1, 8):
            with self.subTest(position=position):
                session = SyncSession()
                session.start(1.0)
                outgoing, outcome = self._complete_probe(session, position)
                self.assertEqual(outcome["probe_position"], position)
                if position == 7:
                    self.assertEqual(len(outgoing), 7)
                else:
                    self.assertEqual(outgoing, b"\xff" * position)
                    self._ack(session, position, now=1.2)
                    actual, outcome = session.handle("time", "INVALID", 1.3)
                    self.assertTrue(outcome["cleanup_complete"])
                    self.assertEqual(len(actual), 7)
                self.assertEqual(session.phase, "actual")

    def test_three_second_deadline_is_shared(self):
        session = SyncSession()
        session.start(1.0)
        _, result = session.handle("ack", None, 4.0)
        self.assertTrue(result["done"])
        self.assertFalse(result["success"])


class HttpApiTests(unittest.TestCase):
    class FakeWorker:
        def __init__(self):
            self.requests = 0

        def request_sync(self):
            self.requests += 1
            return True

    def setUp(self):
        self.cache = DeviceCache()
        self.cache.set_connection(True, "COM_TEST")
        self.cache.ingest("ENV,7,23.4,61.0,OK", now_mono=10.0)
        self.worker = self.FakeWorker()
        self.server = make_server("127.0.0.1", 0, self.cache, self.worker)
        self.thread = threading.Thread(target=self.server.serve_forever, daemon=True)
        self.thread.start()
        self.base = f"http://127.0.0.1:{self.server.server_port}"

    def tearDown(self):
        self.server.shutdown()
        self.server.server_close()
        self.thread.join(timeout=2)

    def test_data_and_static_page(self):
        with urlopen(f"{self.base}/api/data", timeout=2) as response:
            payload = response.read().decode("utf-8")
        self.assertIn('"sensor_status": "OK"', payload)

        with urlopen(f"{self.base}/", timeout=2) as response:
            page = response.read().decode("utf-8")
        self.assertIn("环境监测", page)

    def test_sync_returns_accepted(self):
        request = Request(f"{self.base}/api/sync", method="POST", data=b"")
        with urlopen(request, timeout=2) as response:
            self.assertEqual(response.status, 202)
        self.assertEqual(self.worker.requests, 1)


if __name__ == "__main__":
    unittest.main()
