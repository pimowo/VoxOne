#!/usr/bin/env python3
"""Exercise production ID3 parsing and metadata callbacks with valid MP3 audio."""
from __future__ import annotations

import argparse
import hashlib
from pathlib import Path
import subprocess
import tempfile

import id3_parser_execution_native as parser_harness

PREFIX = parser_harness.PREFIX
ROOT = parser_harness.ROOT

REFERENCE = Path('/data/voxone/voxone-hil/VOXONE-D088-ROOT-20261210T195945Z/media/index221.mp3')


def syncsafe(value: int) -> bytes:
    return bytes((value >> shift) & 0x7f for shift in (21, 14, 7, 0))


def frame(version: int, name: str, payload: bytes) -> bytes:
    if version == 2:
        return name.encode('ascii') + len(payload).to_bytes(3, 'big') + payload
    size = syncsafe(len(payload)) if version == 4 else len(payload).to_bytes(4, 'big')
    return name.encode('ascii') + size + b'\0\0' + payload


def fixture(version: int, mpeg: bytes, cover: bool) -> bytes:
    names = ('TT2', 'TP1', 'TAL') if version == 2 else ('TIT2', 'TPE1', 'TALB')
    body = b''.join(frame(version, name, b'\0' + value) for name, value in
                    zip(names, (b'Test Title', b'Test Artist', b'Test Album')))
    if cover:
        # A complete one-pixel PNG, embedded using the standard PIC/APIC layout.
        png = bytes.fromhex('89504e470d0a1a0a0000000d49484452000000010000000108060000001f15c4890000000b49444154789c636000020000050001a5f645400000000049454e44ae426082')
        payload = b'\0PNG\x03\0' + png if version == 2 else b'\0image/png\0\x03\0' + png
        body += frame(version, 'PIC' if version == 2 else 'APIC', payload)
    return b'ID3' + bytes((version, 0, 0)) + syncsafe(len(body)) + body + mpeg


MAIN = r'''
static std::vector<std::string> titles, albums, artists, dataEvents;
void audio_id3title(const char* x) { titles.emplace_back(x); }
void audio_id3album(const char* x) { albums.emplace_back(x); }
void audio_id3artist(const char* x) { artists.emplace_back(x); }
void audio_id3data(const char* x) { dataEvents.emplace_back(x); }
int main(int argc, char** argv) {
    if(argc != 3) return 2;
    std::ifstream input(argv[1], std::ios::binary);
    std::vector<uint8_t> file((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    if(file.size() < 20) return 2;
    if(std::strcmp(argv[2], "NO-ID3") == 0) {
        Audio parser;
        parser.m_contentlength = file.size();
        const int result = parser.read_ID3_Header(file.data(), file.size());
        const bool pass = result == -1 && parser.m_audioDataSize == file.size() &&
                          file.size() >= 4 && file[0] == 0xff;
        std::printf("case=NO-ID3 parser_result=%d audio_size=%zu expected=%zu RESULT: %s\n",
                    result, parser.m_audioDataSize, file.size(), pass ? "PASS" : "FAIL");
        return pass ? 0 : 1;
    }
    const size_t tagSize = 10 + ((size_t(file[6]) << 21) | (size_t(file[7]) << 14) | (size_t(file[8]) << 7) | file[9]);
    Audio parser;
    AudioBuffer ring;
    parser.m_contentlength = file.size();
    size_t fed = 0;
    const size_t chunks[] = {1600, 7, 37, 511, 3, 1211, 64, 1599, 211};
    for(size_t iteration = 0; iteration < 3000 && parser.m_controlCounter != 100; ++iteration) {
        size_t chunk = std::min(chunks[iteration % 9], file.size() - fed);
        if(chunk) { ring.append(file.data() + fed, chunk); fed += chunk; }
        size_t available = ring.bufferFilled();
        // processWebFile waits for more than one maximum MP3 frame before parsing.
        if(available <= 1600 && fed < file.size()) continue;
        if(!available) continue;
        const int stateBefore = parser.m_controlCounter;
        int requested = parser.read_ID3_Header(ring.m_readPtr, available);
        if(requested < 0 || size_t(requested) > available) {
            std::printf("FAIL invalid advance requested=%d available=%zu state=%d\n", requested, available, parser.m_controlCounter);
            return 1;
        }
        ring.bytesWasRead(size_t(requested));
        if(fed == file.size() && requested == 0 && parser.m_controlCounter == stateBefore && iteration > 50) break;
    }
    bool audio = parser.m_controlCounter == 100 && ring.readPos() == tagSize && file[tagSize] == 0xff;
    if(std::strcmp(argv[2], "RAW") == 0) {
        std::printf("case=RAW audio=%d position=%zu expected=%zu RESULT: %s\n", audio, ring.readPos(), tagSize, audio ? "PASS" : "FAIL");
        return audio ? 0 : 1;
    }
    bool title = titles.size() == 1 && titles[0] == "Test Title";
    bool artist = artists.size() == 1 && artists[0] == "Test Artist";
    bool album = albums.size() == 1 && albums[0] == "Test Album";
    std::printf("case=%s audio=%d title_callback=%d artist_callback=%d album_callback=%d pos=%zu expected=%zu\n",
                argv[2], audio, title, artist, album, ring.readPos(), tagSize);
    for(const auto& x : titles) std::printf("title_callback=%s\n", x.c_str());
    for(const auto& x : albums) std::printf("album_callback=%s\n", x.c_str());
    bool pass = audio && title && artist && album;
    std::printf("RESULT: %s\n", pass ? "PASS" : "FAIL");
    return pass ? 0 : 1;
}
'''


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument('--sanitize', action='store_true')
    ap.add_argument('--evidence-dir', type=Path)
    ap.add_argument('--source', type=Path, default=ROOT/'src/audioI2S/Audio.cpp')
    ap.add_argument('--raw-reference', type=Path, action='append', default=[])
    args = ap.parse_args()
    parser_harness.SOURCE = args.source.read_text()
    reference = REFERENCE.read_bytes()
    tag_size = 10 + sum((reference[6+i] & 0x7f) << (21-7*i) for i in range(4))
    mpeg = reference[tag_size:tag_size+4096]
    if not mpeg.startswith(b'\xff'):
        raise SystemExit('reference audio has no MPEG sync at tag boundary')
    prefix = PREFIX.replace('    void showID3Tag(const char*,const char*) {}',
                            '    void showID3Tag(const char*,const char*);\n    bool latinToUTF8(char*,size_t);')
    prefix = prefix.replace('(131072, 0)', '(262144, 0)')
    prefix = prefix.replace('char chbuf[256] = {};', 'char chbuf[640] = {};')
    callbacks = 'void audio_id3title(const char*); void audio_id3album(const char*); void audio_id3artist(const char*); void audio_id3data(const char*);\n'
    code = prefix.replace('class Audio {', callbacks + 'class Audio {')
    for signature in ('void AudioBuffer::bytesWasRead(size_t br)', 'bool Audio::latinToUTF8(char* buff, size_t bufflen)',
                      'void Audio::showID3Tag(const char* tag, const char* value)',
                      'int Audio::read_ID3_Header(uint8_t *data, size_t len)'):
        code += '\n' + parser_harness.extract_production_method(signature)
    code += '\n' + MAIN
    with tempfile.TemporaryDirectory(prefix='voxone-id3-metadata-') as tmp:
        tmp = Path(tmp)
        src, exe = tmp/'test.cpp', tmp/'test'
        src.write_text(code)
        flags = ['-std=c++17', '-O1', '-g', '-I', str(ROOT)]
        if args.sanitize:
            flags += ['-fsanitize=address,undefined', '-fno-omit-frame-pointer']
        build = subprocess.run(['g++', *flags, str(src), '-o', str(exe)], text=True, capture_output=True)
        print(build.stdout + build.stderr, end='')
        if build.returncode:
            return build.returncode
        failed = False
        for version in (2, 3, 4):
            path = tmp/f'id3v2{version}.mp3'
            path.write_bytes(fixture(version, mpeg, cover=version != 4))
            print(f'fixture={path.name} sha256={hashlib.sha256(path.read_bytes()).hexdigest()}')
            run = subprocess.run([str(exe), str(path), f'ID3v2.{version}'], text=True, capture_output=True)
            print(run.stdout + run.stderr, end='')
            failed |= run.returncode != 0
        no_id3 = tmp/'no-id3.mp3'
        no_id3.write_bytes(mpeg)
        print(f'fixture={no_id3.name} sha256={hashlib.sha256(mpeg).hexdigest()}')
        run = subprocess.run([str(exe), str(no_id3), 'NO-ID3'], text=True, capture_output=True)
        print(run.stdout + run.stderr, end='')
        failed |= run.returncode != 0
        for reference_path in args.raw_reference:
            data = reference_path.read_bytes()
            if not data.startswith(b'ID3'):
                raise SystemExit(f'not an ID3 reference: {reference_path}')
            boundary = 10 + sum((data[6+i] & 0x7f) << (21-7*i) for i in range(4))
            path = tmp/reference_path.name
            path.write_bytes(data[:boundary+4096])
            print(f'fixture={path.name} source={reference_path} tag_size={boundary} sha256={hashlib.sha256(path.read_bytes()).hexdigest()}')
            run = subprocess.run([str(exe), str(path), 'RAW'], text=True, capture_output=True)
            print(run.stdout + run.stderr, end='')
            failed |= run.returncode != 0
        if args.evidence_dir:
            args.evidence_dir.mkdir(parents=True, exist_ok=True)
            (args.evidence_dir/'HARNESS.cpp').write_text(code)
        return 1 if failed else 0


if __name__ == '__main__':
    raise SystemExit(main())
