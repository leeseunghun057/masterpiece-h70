"""H70 설정 웹앱용 로컬 서버.

python -m http.server와 같지만, 브라우저가 예전 파일을 쓰지 않도록 캐시를 끈다.
WebHID는 localhost(보안 출처)에서만 되므로 127.0.0.1에만 연다.

    python serve.py [포트]    (기본 8770)
"""
import functools
import http.server
import os
import sys


class NoCacheHandler(http.server.SimpleHTTPRequestHandler):
    def end_headers(self):
        self.send_header("Cache-Control", "no-store")
        super().end_headers()


def main():
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 8770
    root = os.path.dirname(os.path.abspath(__file__))
    handler = functools.partial(NoCacheHandler, directory=root)
    with http.server.ThreadingHTTPServer(("127.0.0.1", port), handler) as httpd:
        print(f"H70 설정 웹앱: http://localhost:{port}/  (끄려면 이 창을 닫거나 Ctrl+C)")
        httpd.serve_forever()


if __name__ == "__main__":
    main()
