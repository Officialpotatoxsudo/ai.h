#!/usr/bin/env python3
"""Tiny OpenAI-compatible mock for ai.h tests. Usage: mock_server.py PORT"""
import json
import sys
import time
from http.server import BaseHTTPRequestHandler, HTTPServer

fails = {}


def tool_call(name, args):
    return {
        "choices": [{"message": {
            "role": "assistant",
            "content": None,
            "tool_calls": [{
                "id": "call_1",
                "type": "function",
                "function": {"name": name, "arguments": json.dumps(args)},
            }],
        }}],
        "usage": {"prompt_tokens": 10, "completion_tokens": 5},
    }


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_POST(self):
        if not self.path.endswith("/chat/completions"):
            self.reply(404, {"error": {"message": "not found"}})
            return
        n = int(self.headers.get("Content-Length", "0"))
        try:
            body = json.loads(self.rfile.read(n) or b"{}")
        except json.JSONDecodeError:
            self.reply(400, {"error": {"message": "bad json"}})
            return

        messages = body.get("messages") or []
        last = messages[-1] if messages else {}
        prompt = last.get("content") or ""
        tool_result = last.get("role") == "tool"

        if "BAD_KEY" in prompt:
            self.reply(401, {"error": {"message": "bad key"}})
            return
        if "RATE_LIMIT" in prompt:
            self.reply(429, {"error": {"message": "too many requests"}})
            return
        if "SLOW_TIMEOUT" in prompt:
            time.sleep(0.4)
            self.reply(200, {"choices": [{"message": {"role": "assistant", "content": "late"}}]})
            return
        if prompt == "BOOL_YES":
            self.reply(200, {"choices": [{"message": {"role": "assistant", "content": " yes"}}]})
            return
        if prompt == "NUM_42":
            self.reply(200, {"choices": [{"message": {"role": "assistant", "content": "42.5"}}]})
            return
        if prompt == "FENCED_JSON":
            self.reply(200, {"choices": [{"message": {
                "role": "assistant",
                "content": "```json\n{\"ok\":true,\"n\":9}\n```",
            }}]})
            return
        if "FAIL_ONCE" in prompt and fails.get(prompt, 0) == 0:
            fails[prompt] = 1
            self.reply(500, {"error": {"message": "try again"}})
            return

        if body.get("stream"):
            if "STREAM_ERR" in prompt:
                self.stream_error("mid-stream failure")
                return
            self.stream("echo:" + prompt)
            return

        if any("loop forever" in (m.get("content") or "") for m in messages) and body.get("tools"):
            self.reply(200, tool_call("add", {"a": 1, "b": 1}))
            return

        if tool_result:
            self.reply(200, {
                "choices": [{"message": {"role": "assistant",
                                         "content": "final:" + prompt}}],
                "usage": {"prompt_tokens": 10, "completion_tokens": 5},
            })
            return

        if body.get("response_format", {}).get("type") == "json_object":
            self.reply(200, {
                "choices": [{"message": {
                    "role": "assistant",
                    "content": json.dumps({"prompt": prompt, "n": 2}),
                }}],
                "usage": {"prompt_tokens": 10, "completion_tokens": 5},
            })
            return

        if "TOOL_400_RECOVER" in prompt and body.get("tools"):
            self.reply(400, {"error": {
                "message": "tool call validation failed: parameters for tool write_file did not match schema: errors: [missing properties: 'content']",
            }})
            return
        if "Your tool call was rejected" in prompt and body.get("tools"):
            self.reply(200, tool_call("write_file", {
                "path": ".ai-test-dir/recovered.txt",
                "content": "ok",
            }))
            return
        if "edit hello c" in prompt and body.get("tools"):
            self.reply(200, tool_call("edit_file", {
                "path": ".ai-test-dir/hello.c",
                "find": "puts(\"ok\")",
                "replace": "puts(\"edited\")",
            }))
            return
        if "create hello c" in prompt and body.get("tools"):
            self.reply(200, tool_call("write_file", {
                "path": ".ai-test-dir/hello.c",
                "content": "#include <stdio.h>\nint main(void){ puts(\"ok\"); return 0; }\n",
            }))
            return
        if "obj args" in prompt and body.get("tools"):
            self.reply(200, {
                "choices": [{"message": {
                    "role": "assistant",
                    "content": None,
                    "tool_calls": [{
                        "id": "call_obj",
                        "type": "function",
                        "function": {"name": "mul", "arguments": {"a": 6, "b": 7}},
                    }],
                }}],
                "usage": {"prompt_tokens": 10, "completion_tokens": 5},
            })
            return
        if "multiply 6 by 7" in prompt and body.get("tools"):
            self.reply(200, tool_call("mul", {"a": 6, "b": 7}))
            return

        if "chain add 2 and 3" in prompt and body.get("tools"):
            self.reply(200, tool_call("add", {"a": 2, "b": 3}))
            return
        if "recover div" in prompt and body.get("tools"):
            self.reply(200, tool_call("div", {"a": 1, "b": 0}))
            return
        if "loop forever" in prompt and body.get("tools"):
            self.reply(200, tool_call("add", {"a": 1, "b": 1}))
            return

        self.reply(200, {
            "choices": [{"message": {"role": "assistant", "content": "echo:" + prompt}}],
            "usage": {"prompt_tokens": 10, "completion_tokens": 5},
        })

    def stream(self, text):
        self.send_response(200)
        self.send_header("Content-Type", "text/event-stream")
        self.send_header("Cache-Control", "no-cache")
        self.send_header("Connection", "close")
        self.end_headers()
        parts = [text[:5], text[5:]]
        for part in parts:
            if not part:
                continue
            chunk = {"choices": [{"delta": {"content": part}}]}
            self.wfile.write(b"data: " + json.dumps(chunk).encode() + b"\n\n")
            self.wfile.flush()
        self.wfile.write(b"data: [DONE]\n\n")
        self.wfile.flush()
        self.close_connection = True

    def stream_error(self, message):
        self.send_response(200)
        self.send_header("Content-Type", "text/event-stream")
        self.send_header("Connection", "close")
        self.end_headers()
        chunk = {"error": {"message": message}}
        self.wfile.write(b"data: " + json.dumps(chunk).encode() + b"\n\n")
        self.wfile.flush()
        self.close_connection = True

    def reply(self, code, obj):
        data = json.dumps(obj).encode()
        try:
            self.send_response(code)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)
        except BrokenPipeError:
            pass


if __name__ == "__main__":
    HTTPServer(("127.0.0.1", int(sys.argv[1])), Handler).serve_forever()
