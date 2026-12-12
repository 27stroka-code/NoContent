"""Offline EN/RU translator for NoContent's display strings."""

import re
import sys
from pathlib import Path

import ctranslate2
import sentencepiece


ROOT = Path(__file__).resolve().parent / "models"
PROTECTED = re.compile(
    r"https?://[^\s]+|[A-Za-z]:[/\\][^\s|]+|"
    r"[\w.-]+(?:[/\\][\w.-]+)+|[\w-]+\.(?:png|lua|cpp|json|glb|ogg|wav|zip|txt)\b|"
    r"\x1f\d+\x1f|\{[^{}\n]+\}|%\d*\$?[-+.\d]*[a-zA-Z%]|"
    r"\b(?:NoContent|Doriax|OpenGL|Vulkan|Lua|WASD)\b|\bC\+\+|"
    r"\b(?:Ctrl|Shift|Alt|F(?:1[0-2]|[1-9])|[A-Z])(?:\s*\+\s*(?:Ctrl|Shift|Alt|[A-Z0-9]+))*\b"
)
WORDS = {"en": re.compile(r"[А-Яа-яЁё]{2}"), "ru": re.compile(r"[A-Za-z]{2}")}
MARKER = re.compile(r"\[A\d{4}\]")
LINE_BREAK = re.compile(r"(\r\n|\r|\n)")


class Direction:
    def __init__(self, target):
        files = ROOT / ("en_ru" if target == "ru" else "ru_en")
        self.words = WORDS[target]
        self.tokens = sentencepiece.SentencePieceProcessor(model_file=str(files / "sentencepiece.model"))
        self.model = ctranslate2.Translator(str(files / "model"), device="cpu", compute_type="int8", intra_threads=2)

    def translate(self, source):
        return "".join(self.translate_line(line) for line in LINE_BREAK.split(source))

    def translate_line(self, source):
        words = PROTECTED.sub("", source)
        if not self.words.search(words) or MARKER.search(source):
            return source
        protected = {}

        def preserve(match):
            marker = f"[A{1000 + len(protected)}]"
            protected[marker] = match.group()
            return marker

        masked = PROTECTED.sub(preserve, source)
        tokens = self.tokens.encode(masked, out_type=str)
        if len(tokens) > 280:
            return source
        translated = self.model.translate_batch([tokens], beam_size=2, max_decoding_length=420)
        text = self.tokens.decode(translated[0].hypotheses[0]).strip()
        if not text or sorted(MARKER.findall(text)) != sorted(protected):
            return source
        leading = source[:len(source) - len(source.lstrip())]
        trailing = source[len(source.rstrip()):]
        return leading + MARKER.sub(lambda match: protected[match.group()], text) + trailing


def main():
    current = None
    direction = None
    for request in sys.stdin:
        target, _, encoded = request.rstrip("\r\n").partition(" ")
        if target not in WORDS or len(encoded) > 4000:
            print("", flush=True)
            continue
        try:
            source = bytes.fromhex(encoded).decode("utf-8")
            if target != current:
                direction = None
                current = None
                direction = Direction(target)
                current = target
            print(direction.translate(source).encode("utf-8").hex(), flush=True)
        except (ValueError, RuntimeError):
            print("", flush=True)


if __name__ == "__main__":
    main()
