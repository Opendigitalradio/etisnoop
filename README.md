ETISnoop analyser
=================

The **ETISnoop analyser** decodes a RAW ETI (see https://wiki.opendigitalradio.org/Ensemble_Transport_Interface ) file and prints out
its contents in [YAML](https://en.wikipedia.org/wiki/YAML) for easier analysis.

It can show information about the signalling, details about the FIGs,
and extract a DAB+ subchannel into a file.

## Table of contents

- [Building](#building)
  - [Ubuntu 26.04](#ubuntu-2604)
  - [Fedora](#fedora)
  - [Arch Linux](#arch-linux)
  - [macOS](#macos)
- [Usage](#usage)
- [Supported FIGs](#supported-figs)
- [Example FIG carousel statistic output](#example-fig-carousel-statistic-output)
- [About](#about)
- [Faadalyse](#faadalyse)
  - [Installation](#installation)
  - [Example output](#example-output)

Building
--------

**etisnoop** is using autotools. If you do not have a release containing a `./configure` script,
run `./bootstrap.sh` before.

### Ubuntu 26.04

Install the compiler, build tools, and FAAD development headers:

    sudo apt update
    sudo apt install build-essential libfaad-dev

Build and optionally install **etisnoop**:

    ./configure
    make
    sudo make install

The configure script requires a C++17-capable compiler. If `./configure` is not present,
install Autotools and generate it first:

    sudo apt install autoconf automake
    ./bootstrap.sh

### Fedora

Install the compiler, build tools, and FAAD development files:

    sudo dnf install gcc-c++ make faad2-devel

If `./configure` is missing, install Autotools and run `./bootstrap.sh`:

    sudo dnf install autoconf automake
    ./bootstrap.sh

Then build:

    ./configure
    make

### Arch Linux

Install the base development tools and FAAD:

    sudo pacman -S --needed base-devel faad2

If `./configure` is missing, run `./bootstrap.sh` (Autotools is included in
`base-devel`). Then build:

    ./configure
    make

### macOS

Install Apple's command-line developer tools and Homebrew, then install FAAD:

    xcode-select --install
    brew install faad2

Configure with Homebrew's FAAD include and library paths, then build:

    CPPFLAGS="-I$(brew --prefix faad2)/include" \
      LDFLAGS="-L$(brew --prefix faad2)/lib" ./configure
    make

If `./configure` is missing, install Autotools with Homebrew and run
`./bootstrap.sh` before configuring:

    brew install autoconf automake


Usage
-----

```
etisnoop [options] [(-i|-I) filename]

   -i      the file contains RAW ETI
   -I      the file contains FIC
   -v      increase verbosity (can be given more than once)
   -d N    write subchannel N into stream-N.dab
           (superframes with RS coding)
           if the subchannel contains DAB+ audio, save LOAS AAC as stream-N.aac
   -M N    dump subchannel N and extract MOT packet address 1 into stream-N-mot/
           decode SPI objects to XML; retain .spi originals and assets
           (uncompressed MOT directory/body groups)
   -s <filename.yaml>
           statistics mode: decode subchannels, measure audio level, and write service/component statistics to YAML
   -n N    stop analysing after N ETI frames
   -f      analyse FIC carousel (no YAML output)
   -r      analyse FIG rates in FIGs per second
   -R      analyse FIG rates in frames per FIG
   -w      decode CRC-DABMUX and ODR-DabMux watermark.
   -e      decode frames with SYNC error and decode FIGs with invalid CRC
   -F <type>/<ext>
           display only FIGs matching type/ext, with frame and FIB context.
           repeat -F to display multiple FIGs, e.g. -F 0/5 -F 0/1.
           ETI frames are still processed; unrelated frame and MSC details are hidden.
           if the option is not given, all FIGs are displayed.
```

You can open the `stream-N.dab` file in https://www.basicmaster.de/xpadxpert/ 
(remark: in case of DAB rename the `.dab` to `.mp2`)

Hint: subchannel N means the (N+1)th subchannel in a mux (including data subchannels!)

Supported FIGs
--------------

ETISnoop decodes FIG 0, FIG 1, and FIG 2 messages. FIG 5 is recognised and
counted, but its payload is not decoded. FIG 6 and unknown FIG types are
reported as unsupported.

Names and the ETSI allocation of extensions below follow
[ETSI EN 300 401 V2.1.1](https://www.etsi.org/deliver/etsi_en/300400_300499/300401/02.01.01_60/en_300401v020101p.pdf)
(Tables 3, 4 and 5).

| FIG type/ext | ETSI meaning | Support |
| --- | --- | --- |
| 0/0 | Ensemble information | Supported |
| 0/1 | Sub-channel organisation | Supported |
| 0/2 | Service organisation | Supported |
| 0/3 | Service component in packet mode | Supported |
| 0/4 | Service component with Conditional Access in stream mode | Not implemented |
| 0/5 | Service component language | Supported |
| 0/6 | Service linking information | Supported |
| 0/7 | Configuration information | Supported |
| 0/8 | Service component global definition | Supported |
| 0/9 | Country, LTO and International table | Supported |
| 0/10 | Date and time | Supported |
| 0/11 | Region definition | Supported |
| 0/12 | Reserved; no assigned extension | Not implemented |
| 0/13 | User Application information | Supported |
| 0/14 | FEC sub-channel organisation | Supported |
| 0/15 | Automatic Safety Alert (ASA) | Supported |
| 0/16 | Programme Number | Supported |
| 0/17 | Programme Type (PTy) | Supported |
| 0/18 | Announcement support | Supported |
| 0/19 | Announcement switching | Supported |
| 0/20 | Service component information | Not implemented |
| 0/21 | Frequency information (FI) | Supported |
| 0/22 | Transmitter Identification Information (TII) database | Supported |
| 0/23 | Reserved; no assigned extension | Not implemented |
| 0/24 | OE services | Supported |
| 0/25 | OE Announcement support | Supported |
| 0/26 | OE Announcement switching | Supported |
| 0/27 | FM Announcement support | Supported |
| 0/28 | FM Announcement switching | Supported |
| 0/29 | Reserved; no assigned extension | Not implemented |
| 0/30 | Reserved; no assigned extension | Not implemented |
| 0/31 | FIC redirection | Supported |
| 1/0 | Ensemble label | Supported |
| 1/1 | Programme service label | Supported |
| 1/2 | Reserved; no assigned label extension | Not implemented |
| 1/3 | Reserved; no assigned label extension | Not implemented |
| 1/4 | Service component label | Supported |
| 1/5 | Data service label | Supported |
| 1/6 | X-PAD User Application label | Supported |
| 1/7 | Reserved; no assigned label extension | Not implemented |
| 2/0 | Ensemble extended label | Supported |
| 2/1 | Programme service extended label | Supported |
| 2/2 | Reserved; no assigned label extension | Not implemented |
| 2/3 | Reserved; no assigned label extension | Not implemented |
| 2/4 | Service component extended label | Supported |
| 2/5 | Data service extended label | Supported |
| 2/6 | X-PAD User Application extended label | Supported |
| 2/7 | Reserved; no assigned label extension | Not implemented |
| 3/x | No assigned FIG type/extension | Not supported |
| 4/x | No assigned FIG type/extension | Not supported |
| 5/x | FIDC; payload not decoded | Header only |
| 6/x | Conditional Access; defined by ETSI TS 102 367 | Not supported |
| 7/x | Unknown FIG type | Not supported |
| 8/x | Unknown FIG type | Not supported |
| 9/x | Unknown FIG type | Not supported |

Support is based on the available decoder implementation and should not be
interpreted as full conformance with all variants of the relevant ETSI
specifications.

FIG 0/15 output includes EWS heartbeat and alert signalling, location codes,
and their WGS84 geographic bounds. For sub-coded areas, the output reports an
enclosing bounds range.

Example FIG carousel statistic output
-------------------------------------

Using `-r` parameter a FIG statistic will be printed at the end of a file.

```
CAROUSEL FIG T/EXT  AVG  (COUNT) -   AVG  (COUNT) -  LEN - LENGTH HISTOGRAM               IN FIB(S)
CAROUSEL FIG 0/ 0  10.42 (  237) -  10.42 (  237) -  5.0 [▁▁▁▁▁▇▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁] -  0
CAROUSEL FIG 0/ 1  31.34 (  714) -  10.42 (  237) - 23.7 [▁▁▁▁▁▁▁▁▁▁▁▁▁▄▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▇] -  0 1 2
CAROUSEL FIG 0/ 2  62.54 ( 1424) -  10.42 (  237) - 15.5 [▁▁▁▁▁▁▄▁▄▁▁▄▁▁▁▁▄▁▁▁▁▁▁▁▁▁▇▁▁▁] -  0 1 2
CAROUSEL FIG 0/ 3  10.42 (  237) -  10.42 (  236) -  6.0 [▁▁▁▁▁▁▇▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁] -  0
CAROUSEL FIG 0/ 5  16.07 (  365) -   1.01 (   22) -  3.2 [▁▁▁▇▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁] -  0 1 2
CAROUSEL FIG 0/ 6   3.12 (   69) -   1.27 (   28) -  7.0 [▁▁▁▇▁▁▁▇▄▁▂▁▁▁▁▁▁▁▁▁▂▁▁▁▁▁▁▁▁▁] -  0 1 2
CAROUSEL FIG 0/ 7  10.42 (  237) -  10.42 (  237) -  3.0 [▁▁▁▇▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁] -  0
CAROUSEL FIG 0/ 8  10.36 (  230) -   1.01 (   22) -  8.1 [▁▁▁▁▁▂▁▁▁▇▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁] -  0 2
CAROUSEL FIG 0/ 9   1.01 (   23) -   1.01 (   23) -  4.0 [▁▁▁▁▇▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁] -  0 1 2
CAROUSEL FIG 0/10   1.01 (   23) -   1.01 (   23) -  7.0 [▁▁▁▁▁▁▁▇▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁] -  0 1 2
CAROUSEL FIG 0/13  17.35 (  389) -   1.01 (   22) -  8.1 [▁▁▁▁▁▁▁▁▇▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁] -  0 1 2
CAROUSEL FIG 0/14   1.01 (   22) -   1.01 (   21) -  2.0 [▁▁▇▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁] -  0 2
CAROUSEL FIG 0/17   9.55 (  217) -   0.99 (   22) -  7.7 [▁▁▁▁▁▇▁▁▁▅▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁] -  0 1 2
CAROUSEL FIG 0/18  10.73 (  244) -   0.99 (   22) -  7.7 [▁▁▁▁▁▁▁▇▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁] -  0 1
CAROUSEL FIG 1/ 0   0.99 (   22) -   0.99 (   22) - 21.0 [▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▇▁▁▁▁▁▁▁▁] -  1 2
CAROUSEL FIG 1/ 1  15.93 (  362) -   0.99 (   22) - 21.0 [▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▇▁▁▁▁▁▁▁▁] -  1 2
CAROUSEL FIG 1/ 5   0.99 (   22) -   0.99 (   22) - 23.0 [▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▇▁▁▁▁▁▁] -  1 2
```

About
-----

This is a contribution from CSP.it, now developed by Opendigitalradio,
and is published under the terms of the GNU GPL v3 or later.
See LICENCE for more information.


Faadalyse
=========

**faadalyse** can extract the audio from `.dabp` files created with [ODR-AudioEnc](https://github.com/Opendigitalradio/ODR-AudioEnc),
and is designed to do more in-depth analysis of the AAC encoding using a modified
libfaad.

Installation
------------

To install, download (latest) [faad2-2.8.8](https://sourceforge.net/projects/faac/files/faad2-src/faad2-2.8.0/), extract it into the etisnoop-folder and run

    cd faad2-2.8.8/
    ./configure 
    make

You can patch that faad library to display additional information you need.

Remark: Do **not** run make install.

Then run

    make -f Makefile.faadalyse
    ./faadalyse

Example output
--------------

```
./faadalyse /tmp/file.dabp 96 | head -30
Faadalyse -- A .dabp file analyser
  www.opendigitalradio.org
 compiled at Dec  3 2024 21:23:42
Analysing /tmp/file.dabp 96kbps
DAB+ decode: Found valid FireCode at 0
DAB+ decode: We have 1024 bytes of data
DAB+ decode: Found valid FireCode at 0
DAB+ decode: We have 2048 bytes of data
		DAB+ decode:
			firecode           0x30b0
			rfa                  0
			dac_rate             1
			sbr_flag             0
			aac_channel_mode     1
			ps_flag              0
			mpeg_surround_config 0
			num_aus              6
		DAB+ decode: AU start
			AU[0] 11 0xb
			AU[1] 216 0xd8
			AU[2] 432 0x1b0
			AU[3] 648 0x288
			AU[4] 864 0x360
			AU[5] 1080 0x438
DAB+ decode:		Copy au 0 of size 203
DAB+ decode:		Copy au 1 of size 214
DAB+ decode:		Copy au 2 of size 214
DAB+ decode:		Copy au 3 of size 214
DAB+ decode:		Copy au 4 of size 214
DAB+ decode:		Copy au 5 of size 238
DAB+ decode: Found valid FireCode at 0
DAB+ decode: We have 608 bytes of data
DAB+ decode: Found valid FireCode at 0
DAB+ decode: We have 1632 bytes of data

```
