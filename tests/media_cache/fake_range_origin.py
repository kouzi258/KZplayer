#!/usr/bin/env python3

import argparse
import ipaddress
import json
import re
import socket
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer


MAX_PAYLOAD_BYTES = 64 * 1024 * 1024
MAX_CONTROL_BYTES = 64 * 1024
RANGE_PATTERN = re.compile(r"^bytes=(\d+)-(\d*)$")


def default_profile():
    return {
        "delay_ms": 0,
        "bytes_per_second": 0,
        "disconnect_after_bytes": 0,
        "disconnect_first_requests": 0,
        "truncate_after_bytes": 0,
        "ignore_range": False,
        "reported_total_delta": 0,
        "status": 0,
        "etag": '"fixture-v1"',
        "last_modified": "Wed, 29 Jul 2026 00:00:00 GMT",
        "required_token": "",
    }


def default_counters():
    return {
        "head_requests": 0,
        "get_requests": 0,
        "range_requests": 0,
        "bytes_sent": 0,
        "connections_closed_early": 0,
        "authorization_headers": [],
        "ranges": [],
    }


class OriginState:
    def __init__(self, payload):
        self.payload = payload
        self.profile = default_profile()
        self.counters = default_counters()
        self.lock = threading.Lock()

    def profile_snapshot(self):
        with self.lock:
            return dict(self.profile)

    def reset(self):
        with self.lock:
            self.profile = default_profile()
            self.counters = default_counters()

    def update_profile(self, document):
        allowed = set(default_profile())
        if not isinstance(document, dict) or set(document) - allowed:
            raise ValueError("unknown or invalid profile field")

        profile = default_profile()
        profile.update(document)
        integer_fields = (
            "delay_ms",
            "bytes_per_second",
            "disconnect_after_bytes",
            "disconnect_first_requests",
            "truncate_after_bytes",
            "reported_total_delta",
            "status",
        )
        for field in integer_fields:
            value = profile[field]
            if isinstance(value, bool) or not isinstance(value, int):
                raise ValueError(field + " must be an integer")

        if not 0 <= profile["delay_ms"] <= 10000:
            raise ValueError("delay_ms is out of range")
        if not 0 <= profile["bytes_per_second"] <= 1024 * 1024 * 1024:
            raise ValueError("bytes_per_second is out of range")
        if not 0 <= profile["disconnect_after_bytes"] <= MAX_PAYLOAD_BYTES:
            raise ValueError("disconnect_after_bytes is out of range")
        if not 0 <= profile["disconnect_first_requests"] <= 100:
            raise ValueError("disconnect_first_requests is out of range")
        if not 0 <= profile["truncate_after_bytes"] <= MAX_PAYLOAD_BYTES:
            raise ValueError("truncate_after_bytes is out of range")
        if not -MAX_PAYLOAD_BYTES <= profile["reported_total_delta"] <= MAX_PAYLOAD_BYTES:
            raise ValueError("reported_total_delta is out of range")
        if profile["status"] != 0 and not 400 <= profile["status"] <= 599:
            raise ValueError("status must be zero or an HTTP error")
        if not isinstance(profile["ignore_range"], bool):
            raise ValueError("ignore_range must be boolean")
        if not isinstance(profile["etag"], str) or len(profile["etag"]) > 256:
            raise ValueError("etag is invalid")
        if (
            not isinstance(profile["last_modified"], str)
            or len(profile["last_modified"]) > 256
        ):
            raise ValueError("last_modified is invalid")
        if (
            not isinstance(profile["required_token"], str)
            or len(profile["required_token"]) > 512
        ):
            raise ValueError("required_token is invalid")

        with self.lock:
            self.profile = profile

    def count(self, field, amount=1):
        with self.lock:
            self.counters[field] += amount

    def record_authorization(self, value):
        with self.lock:
            self.counters["authorization_headers"].append(value)

    def record_range(self, value):
        with self.lock:
            self.counters["ranges"].append(value)

    def snapshot(self):
        with self.lock:
            result = dict(self.counters)
            result["profile"] = dict(self.profile)
            result["payload_size"] = len(self.payload)
            return result


class FakeRangeOriginHandler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    server_version = "QtMusicFakeRangeOrigin/1"

    @property
    def origin_state(self):
        return self.server.origin_state

    def log_message(self, fmt, *args):
        sys.stderr.write(
            "%s - %s\n" % (self.address_string(), fmt % args)
        )
        sys.stderr.flush()

    def _is_loopback(self):
        try:
            return ipaddress.ip_address(
                self.client_address[0]
            ).is_loopback
        except ValueError:
            return False

    def _send_json(self, status, document):
        body = json.dumps(
            document, separators=(",", ":"), sort_keys=True
        ).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Connection", "close")
        self.end_headers()
        if self.command != "HEAD":
            self.wfile.write(body)
        self.close_connection = True

    def _send_empty(self, status):
        self.send_response(status)
        self.send_header("Content-Length", "0")
        self.send_header("Connection", "close")
        self.end_headers()
        self.close_connection = True

    def do_HEAD(self):
        if self.path == "/media":
            self._serve_media(head_only=True)
            return
        self._send_empty(404)

    def do_GET(self):
        if self.path == "/media":
            self._serve_media(head_only=False)
            return
        if self.path == "/__state":
            if not self._is_loopback():
                self._send_empty(403)
                return
            self._send_json(200, self.origin_state.snapshot())
            return
        self._send_empty(404)

    def do_POST(self):
        if not self._is_loopback():
            self._send_empty(403)
            return
        if self.path == "/__reset":
            self.origin_state.reset()
            self._send_json(200, {"ok": True})
            return
        if self.path != "/__control":
            self._send_empty(404)
            return

        try:
            length = int(self.headers.get("Content-Length", "0"))
        except ValueError:
            self._send_empty(400)
            return
        if length <= 0 or length > MAX_CONTROL_BYTES:
            self._send_empty(400)
            return
        try:
            document = json.loads(
                self.rfile.read(length).decode("utf-8")
            )
            self.origin_state.update_profile(document)
        except (UnicodeDecodeError, json.JSONDecodeError, ValueError) as error:
            self._send_json(400, {"error": str(error)})
            return
        self._send_json(200, {"ok": True})

    def _serve_media(self, head_only):
        payload = self.origin_state.payload
        profile = self.origin_state.profile_snapshot()
        authorization = self.headers.get("Authorization", "")
        self.origin_state.record_authorization(authorization)
        required_token = profile["required_token"]
        if required_token and authorization != "Bearer " + required_token:
            self._send_empty(401)
            return
        if head_only:
            self.origin_state.count("head_requests")
        else:
            self.origin_state.count("get_requests")
            if (profile["disconnect_first_requests"] > 0
                    and self.origin_state.snapshot()["get_requests"] > profile["disconnect_first_requests"]):
                profile["disconnect_after_bytes"] = 0

        delay = profile["delay_ms"] / 1000.0
        if delay > 0:
            time.sleep(delay)

        forced_status = profile["status"]
        if forced_status:
            self._send_empty(forced_status)
            return

        range_header = self.headers.get("Range", "")
        has_range = bool(range_header)
        if has_range:
            self.origin_state.count("range_requests")
            self.origin_state.record_range(range_header)

        start = 0
        end = len(payload) - 1
        response_status = 200
        if has_range and not profile["ignore_range"]:
            match = RANGE_PATTERN.fullmatch(range_header.strip())
            if not match:
                self._send_range_error(len(payload))
                return
            start = int(match.group(1))
            if start >= len(payload):
                self._send_range_error(len(payload))
                return
            requested_end = match.group(2)
            if requested_end:
                end = min(int(requested_end), len(payload) - 1)
                if end < start:
                    self._send_range_error(len(payload))
                    return
            response_status = 206

        body = payload[start : end + 1]
        self.send_response(response_status)
        self.send_header("Accept-Ranges", "bytes")
        self.send_header("Content-Type", "audio/mpeg")
        self.send_header("ETag", profile["etag"])
        self.send_header("Last-Modified", profile["last_modified"])
        self.send_header("Content-Length", str(len(body)))
        if response_status == 206:
            reported_total = max(
                1,
                len(payload) + profile["reported_total_delta"],
            )
            self.send_header(
                "Content-Range",
                "bytes %d-%d/%d" % (start, end, reported_total),
            )
        self.send_header("Connection", "close")
        self.end_headers()
        self.close_connection = True

        if head_only:
            return
        self._write_body(body, profile)

    def _send_range_error(self, payload_size):
        self.send_response(416)
        self.send_header(
            "Content-Range", "bytes */%d" % payload_size
        )
        self.send_header("Content-Length", "0")
        self.send_header("Connection", "close")
        self.end_headers()
        self.close_connection = True

    def _write_body(self, body, profile):
        limit = len(body)
        forced_disconnect = profile["disconnect_after_bytes"]
        truncated = profile["truncate_after_bytes"]
        if forced_disconnect > 0:
            limit = min(limit, forced_disconnect)
        if truncated > 0:
            limit = min(limit, truncated)

        rate = profile["bytes_per_second"]
        chunk_size = 16 * 1024
        sent = 0
        try:
            while sent < limit:
                count = min(chunk_size, limit - sent)
                self.wfile.write(body[sent : sent + count])
                self.wfile.flush()
                sent += count
                self.origin_state.count("bytes_sent", count)
                if rate > 0 and sent < limit:
                    time.sleep(count / float(rate))
        except (BrokenPipeError, ConnectionResetError):
            self.origin_state.count("connections_closed_early")
            return

        if limit < len(body):
            self.origin_state.count("connections_closed_early")
        if forced_disconnect > 0 and forced_disconnect < len(body):
            try:
                self.connection.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass
            self.connection.close()


class FakeRangeOriginServer(ThreadingHTTPServer):
    daemon_threads = True
    allow_reuse_address = True

    def __init__(self, address, state):
        super().__init__(address, FakeRangeOriginHandler)
        self.origin_state = state


def generated_payload(size, seed):
    return bytes(
        ((index * 31 + seed) & 0xFF)
        for index in range(size)
    )


def parse_arguments():
    parser = argparse.ArgumentParser()
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=0)
    parser.add_argument("--size", type=int, default=256 * 1024)
    parser.add_argument("--seed", type=int, default=17)
    arguments = parser.parse_args()
    if arguments.host != "127.0.0.1":
        parser.error("only 127.0.0.1 is allowed")
    if not 1 <= arguments.size <= MAX_PAYLOAD_BYTES:
        parser.error("size is out of range")
    if not 0 <= arguments.port <= 65535:
        parser.error("port is out of range")
    return arguments


def main():
    arguments = parse_arguments()
    state = OriginState(
        generated_payload(arguments.size, arguments.seed)
    )
    server = FakeRangeOriginServer(
        (arguments.host, arguments.port), state
    )
    ready = {
        "event": "ready",
        "host": arguments.host,
        "port": server.server_address[1],
        "size": arguments.size,
        "seed": arguments.seed,
    }
    print(
        json.dumps(ready, separators=(",", ":"), sort_keys=True),
        flush=True,
    )
    try:
        server.serve_forever(poll_interval=0.1)
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
