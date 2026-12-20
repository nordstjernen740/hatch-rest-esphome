"""Compile and run the stock-sound library pager against a fixture card layout."""
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]


def test_local_library(tmp_path):
    host = ROOT / "tests/host/sd_cache"
    component = ROOT / "esphome/components/sd_cache"
    executable = tmp_path / "library_test"
    subprocess.run([
        shutil.which("c++"), "-std=c++20", "-Wall", "-Wextra", "-Werror",
        "-I", str(host), "-I", str(component), str(host / "library_test.cpp"),
        "-o", str(executable),
    ], check=True)
    subprocess.run([str(executable)], check=True)


def test_a_file_onto_the_card(tmp_path):
    """library_fetch.h: the copying code itself, against a folder here and a pretend web address."""
    host = ROOT / "tests/host/sd_cache"
    component = ROOT / "esphome/components/sd_cache"
    executable = tmp_path / "fetch_test"
    card = tmp_path / "card"
    card.mkdir()
    subprocess.run([
        shutil.which("c++"), "-std=c++20", "-Wall", "-Wextra", "-Werror",
        "-I", str(host), "-I", str(component), str(host / "fetch_test.cpp"),
        "-o", str(executable),
    ], check=True)
    subprocess.run([str(executable), str(card)], check=True)


def test_my_recordings(tmp_path):
    """recordings.h: names, the upload from its first piece to the file in place, deleting and renaming."""
    host = ROOT / "tests/host/sd_cache"
    component = ROOT / "esphome/components/sd_cache"
    executable = tmp_path / "recordings_test"
    card = tmp_path / "card"
    card.mkdir()
    subprocess.run([
        shutil.which("c++"), "-std=c++20", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
        "-I", str(host), "-I", str(component), str(host / "recordings_test.cpp"),
        "-o", str(executable),
    ], check=True)
    subprocess.run([str(executable), str(card)], check=True)


def test_a_recording_in_pieces(tmp_path):
    """recording_pieces.h: bounded base64, the checksum, and a transfer in pieces into the page's own upload."""
    host = ROOT / "tests/host/sd_cache"
    component = ROOT / "esphome/components/sd_cache"
    executable = tmp_path / "pieces_test"
    card = tmp_path / "card"
    card.mkdir()
    subprocess.run([
        shutil.which("c++"), "-std=c++20", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
        "-I", str(host), "-I", str(component), str(host / "pieces_test.cpp"),
        "-o", str(executable),
    ], check=True)
    subprocess.run([str(executable), str(card)], check=True)


def test_a_folder_is_read_once_and_pages_are_the_same(tmp_path):
    """library_index.h: listing a folder from what was read once gives, page for page, what reading the card for
    every page gives; it is read again only after a file was added, removed or renamed."""
    host = ROOT / "tests/host/sd_cache"
    component = ROOT / "esphome/components/sd_cache"
    executable = tmp_path / "library_index_test"
    subprocess.run([
        shutil.which("c++"), "-std=c++20", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
        "-I", str(host), "-I", str(component), str(host / "library_index_test.cpp"),
        "-o", str(executable),
    ], check=True)
    assert "library index ok" in subprocess.run([str(executable), str(tmp_path)], check=True, capture_output=True, text=True).stdout


def test_preview(tmp_path):
    import struct
    import wave
    exe = tmp_path / "preview"
    subprocess.run([shutil.which("c++"), "-std=c++20", "-Wall", "-Wextra", "-Werror",
                    "-I", str(ROOT / "esphome/components/sd_cache"),
                    str(ROOT / "tests/host/sd_cache/preview_test.cpp"), "-o", str(exe)], check=True)
    sounds = tmp_path / "Sleep_Sounds"
    sounds.mkdir()
    for name, hz, channels, samples in [("stereo", 44100, 2, [32767, -32767] * 44100 * 6),
                                         ("mono", 16000, 1, [32767, -32768] * 500)]:
        with wave.open(str(sounds / f"{name}.wav"), "wb") as w:
            w.setparams((channels, 2, hz, 0, "NONE", ""))
            w.writeframes(struct.pack(f"<{len(samples)}h", *samples))
    (sounds / "empty.wav").write_bytes(b"")
    (sounds / "bad.wav").write_bytes(b"RIFF0000WAVEdata" + b"\xff" * 50)
    (sounds / "music.mp3").write_bytes(b"ID3\x04\0\0\0\x01\0\0" + b"z" * 16384 + b"a" * 3000 + b"end")
    subprocess.run([str(exe), str(tmp_path)], check=True)
