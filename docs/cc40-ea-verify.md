# CC-40 Editor/Assembler VERIFY: notes for hardware review

Jim, I've been digging into the CC-40 Editor/Assembler storage problems, with
Codex helping trace the code and run the tests. I think we've found a specific
bug in HEXTIr's VERIFY handling. I'd like you to review this and try it on your
hardware before we call it fixed.

E/A can save a file correctly and still fail VERIFY because it checks the file
one record at a time. HEXTIr currently expects each VERIFY request to contain
the entire file. Those are different things, and TI's original code gives us
a good way to establish which behavior E/A expects.

## What goes wrong

In the captured BEEP example, `SAVE 101.BEEP R=80` produces five records:
2, 69, 78, 72 and 52 bytes. That is 273 bytes of actual data. HEXTIr's existing
DISPLAY writer adds a CR/LF separator after each record, making the SD file
283 bytes long.

E/A then sends those same five records back in separate VERIFY commands.
The first request is just two bytes. The existing `drv_verify()` compares
that length with the whole 283-byte file and returns error 12, even though the
two bytes match perfectly. Removing that size check alone would not fix it:
VERIFY also needs to skip the separators that HEXTIr added when saving.

That is why I'm calling this a compatibility bug. A file which the existing
WRITE and READ routines can round-trip correctly fails VERIFY solely because
VERIFY uses a different idea of where a record ends. This failure reproduces
with filesystem and bus stubs, without depending on physical transfer timing.

## The original TI evidence

These are scans I made from CB Wilson's TI material. The included page images
are reference evidence, not source code being relicensed as part of this patch.
Original filenames, page numbers and SHA-256 hashes are recorded in
[the provenance file](evidence/provenance.json).

- **E/A User's Guide:** `1983-CC40-Editor-Assembler_Manual.pdf`, printed pages
  76-78, PDF pages 88-90. [SAVE's description](evidence/ea-save-76.png) and
  [examples](evidence/ea-save-77.png) document the optional record size.
  [VERIFY's description](evidence/ea-verify-78.png) says it compares memory
  text with the saved file, reports I/O error 24 for differing characters,
  and takes no record-size parameter. Another scan of this manual is
  [available at WHTech](https://ftp.whtech.com/hexbus_cc40_ti74/CC40%20Editor-Assembler/CC4o%20EA%20Users%20Guide%20chapt%204-8.pdf);
  its PDF page numbering differs.
- **Wafertape source:** `1982-Wafertape_70C20_DSR_3.pdf`, listing MT358F10,
  dated August 9, 1982. [Page 19](evidence/wafertape-verify-19.png) labels
  `XVERIF` at `>F941` as "verify record." It advances to the next record
  through `RSINC` at `>F94B`, reads that record's length through `RDL` at
  `>F951`, and compares the length at `>F954` and `>F959`. A length mismatch
  returns `RSVERI = >18`, decimal 24, at `>F95E/>F95F`. The following loop
  compares the stored data with incoming bus data, retaining a mismatch flag.
- **E/A cartridge execution:** the emulator capture sends command `>0C`
  separately for the five records above. Their payloads are included in
  [the regression fixture](../tests/cc40_ea_beep_records.json). These are
  captures using the E/A cartridge and HX5102 ROM in MAME, not a physical
  Wafertape or HEXTIr recording. Cartridge inspection also identifies the
  VERIFY wrapper at CPU `>562B`, using the shared IOS call at `>563C`.

The TI listing is the primary source for that implementation's record behavior.
I have not yet matched it against a ROM dump from my actual Wafertape drive.
The tests use the captured E/A data to demonstrate the HEXTIr failure; they do
not claim to emulate every detail of that TI listing.

## What this patch changes

The production change is confined to `src/drive.cpp`. It makes VERIFY compare
the next sequential DISPLAY record's length and contents, skipping its stored
delimiter afterwards. A difference returns 24; end of file returns 7.

It doesn't detect E/A. It uses the file attributes and logical file channel
already held by HEXTIr, so other programs using ordinary sequential DISPLAY
files get the same behavior. BASIC/raw channels 0 and 254, INTERNAL files and
relative files retain their existing whole-file length check. OPEN, READ,
WRITE and the SD file format are unchanged.

The patch also handles short SD reads and filesystem failures, tracks bytes
received from the host separately from bytes read from SD, and releases the
bus on an aborted receive. A content mismatch consumes the complete record
so the next request stays aligned. A length mismatch drains the request but
leaves the file position unchanged for a retry. That last policy is a review
choice, not a claim that TI's tape firmware did exactly the same thing.

This is a limited first fix. It does not make HEXTIr a complete Wafertape
replacement or solve arbitrary crunched/binary E/A records. DISPLAY parsing
still has limitations, and relative/INTERNAL record VERIFY needs separate work.

## The separate E/A cartridge repair

We also found why the preserved cartridge's line editor displayed `00000`
instead of useful line numbers. The decimal formatter steps through a table
of five 16-bit divisors, but the byte at CPU `>5459` was `FF`. Changing it to
`02` makes the table index advance by two bytes:

```text
>5458: 78 FF 6A   ADD %>FF,R106   before
>5458: 78 02 6A   ADD %>02,R106   after
```

This is one changed byte. It touches no storage or VERIFY routines. The
corrected image passes the AUTO/LIST line-editor checks in MAME; physical
cartridge testing is still needed. We don't know whether the bad byte came
from original code, a later modification, or preservation damage.

The file offset depends on the ROM layout:

| Image | Bytes | File offset | Change |
|---|---:|---|---|
| Multicart E/A | 32,768 | `>5459` | `FF` to `02` |
| MAME E/A + Memo Processor | 65,536 | `>0459` | `FF` to `02` |

Known SHA-1 hashes, original then repaired:

```text
Multicart: e1dba012484a717887d1eb1385242bc36597db4d
           123b6d981c0a5f9c6a2dec4fa000c29397bfb943
MAME:      565a00d688d6aac6eb688e3570d42e0236d2fcb2
           55435ad81cc7167b31a240499240c03bb2ccc298
```

Keep the original dump and patch a copy only after checking the layout and
hash. The cartridge images themselves are not included in this PR.

## What has been tested

The host tests compile selected actual routines from `drive.cpp` against
filesystem and transport stubs. Unmodified upstream reproduces error 12 on
the first matching record. The patch passes 20 regression groups, including
all five matching records, changed data, EOF, length mismatches, multiple
channels, quoted newlines, short reads and aborted transfers.

Both native AVR Makefile configurations build with AVR-GCC 15.2.0. Flash use
increases by 398 bytes: 29,528 to 29,926 for `config`, and 29,534 to 29,932 for
`config-arduino`. Static RAM remains 1,632 bytes; this does not measure stack
or heap usage. Both versions produce the same existing `hex_get_data`
array/pointer declaration warning. These are not Arduino IDE builds.

```text
python tests/test_verify.py --out ../hextir-verify-results
make CONFIG=config all
make CONFIG=config-arduino all
```

Tests require Python 3 and a host C++17 compiler (`g++`, or `--compiler PATH`).
To reproduce the old failure, use `--baseline --source PATH/TO/ORIGINAL/drive.cpp`.
Baseline PASS means the expected old failure reproduced.
The baseline commit is `476469497ae015df184139eb594b70572dcb6f61`.

## What I'd like you to try on hardware

I'd like to keep this as a draft until you've had a chance to check it on your
board. Use your normal board-specific programming procedure; the commands
above only build the firmware.

1. Check ordinary BASIC SAVE/OLD and whole-program VERIFY as a baseline.
2. With a working E/A cartridge, enter [the BEEP source](../tests/cc40_ea_beep.asm),
   including a final empty editor line to match the fixture. Save using `R=80`, then COPY
   it into a fresh editor session and check the source. Use your configured
   device number; 101 was the HX5102 capture's address.
3. VERIFY the unchanged source: it should succeed. Change one character in
   memory without saving and VERIFY again: it should report I/O error 24.
4. Reopen and repeat, then try default SAVE, longer files, and normal BASIC
   DISPLAY files. Check that an error doesn't spoil the next operation.
5. If those pass, try the full save, reload, assemble, link and run workflow.

The scanner reads a record once to find its end, then reads it again to compare.
Please pay particular attention to the delay before it accepts host data.
The host tests don't establish real Hexbus timing, SD behavior, the full OPEN
lifecycle, or end-to-end compatibility with the modified AVR firmware.

My goal here is to get reliable assembly development working on the CC-40.
The original TI sources give us a concrete reason for this change, but your
hardware test is still needed before treating it as a release fix.
