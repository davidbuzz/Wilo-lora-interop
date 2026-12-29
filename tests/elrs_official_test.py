#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Checks this project's ExpressLRS packets against ExpressLRS 3.6.3's own source, compiled for the PC.
usage: elrs_official_test.py [folder of an ExpressLRS 3.6.3 checkout]     (without: fetches it, needs a network)"""
import pathlib, subprocess, sys, tempfile
TAG, COMMIT = "3.6.3", "288efe1acf223e479f81349d68dda5505135301a"
here = pathlib.Path(__file__).resolve().parent
with tempfile.TemporaryDirectory() as t:
    t = pathlib.Path(t)
    elrs = pathlib.Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else t / "elrs"
    if len(sys.argv) < 2:
        subprocess.run(["git", "clone", "-q", "--depth", "1", "-b", TAG, "https://github.com/ExpressLRS/ExpressLRS", elrs], check=True, stderr=subprocess.DEVNULL)
    head = subprocess.run(["git", "-C", elrs, "rev-parse", "HEAD"], capture_output=True, text=True, check=True).stdout.strip()
    if head != COMMIT: sys.exit("this is not ExpressLRS " + TAG)
    src = elrs / "src"; lib = src / "lib"
    (t / "ours.h").write_text("""#include <stdbool.h>
#include <stdint.h>
void ours_order(const uint8_t *,uint8_t *);bool ours_receive(const uint8_t *,const uint8_t *,uint32_t,bool,unsigned,uint16_t *);
bool ours_send(const uint8_t *,uint32_t,const uint16_t *,bool,uint8_t *);void ours_answer(const uint8_t *,unsigned,unsigned,int,bool,bool,uint8_t *);
void ours_msp_start(void);bool ours_msp(unsigned,const uint8_t *,bool *,uint8_t *);
""")
    subprocess.run(["gcc", "-O2", "-w", "-I", here.parent / "esp32s3-lora24/main/common", "-c", here / "elrs_official_ours.c", "-o", t / "ours.o"], check=True)
    inc = [f"-I{d}" for d in [t, src / "include"] + sorted(p for p in lib.iterdir() if p.is_dir())]
    flags = ["-std=c++17", "-O2", "-w", "-fpermissive", "-DPROGMEM=", "-DUNIT_TEST=1", "-DTARGET_NATIVE", "-DCRSF_RX_MODULE", "-DCRSF_TX_MODULE", "-DRADIO_SX128X=1", "-DRegulatory_Domain_ISM_2400=1"]
    # Sender and receiver in one program: their headers allow only one of them, their OTA.cpp both
    (t / "ota.cpp").write_text('#include "targets.h"\n#include "OTA.h"\n#include "common.h"\n#include "CRSF.h"\n#define TARGET_TX 1\n#define TARGET_RX 1\n#include "%s"\n' % (lib / "OTA/OTA.cpp"))
    files = [t / "ota.cpp", lib / "CRC/crc.cpp", lib / "FHSS/FHSS.cpp", lib / "FHSS/random.cpp", lib / "StubbornReceiver/stubborn_receiver.cpp", here / "elrs_official_test.cpp"]
    subprocess.run(["g++", *flags, *inc, *files, t / "ours.o", "-o", t / "test"], check=True)
    sys.exit(subprocess.run([t / "test"]).returncode)
