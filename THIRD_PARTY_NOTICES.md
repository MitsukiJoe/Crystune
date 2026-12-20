# Third-party notices

Crystune’s own code uses the [MIT License](LICENSE). These notices cover the bundled decoder, icon artwork and normal Cargo dependencies across supported targets. Source links for unmodified crates download the exact versions used.

## Where to find the source

发行包内的 `docs/third-party-sources.zip` 包含修改过的 MKV 模块完整源码、Musepack 的 `minimax.h` 及相应许可文件。下方链接可下载对应版本的上游源码。

The source supplement `docs/third-party-sources.zip` is included in each binary package. In a source checkout the same project files are under `core/third_party/`. The supplement also contains the compiler’s standard library notices in `rust/COPYRIGHT-library.html`.

## Symphonia · MPL-2.0

Copyright (c) 2019-2026 The Project Symphonia Developers.

The components below, including our modifications, are available under the [Mozilla Public License 2.0](https://mozilla.org/MPL/2.0/). The complete patched MKV crate, license and change notes are in `core/third_party/symphonia-format-mkv/` in the supplement. Other Symphonia sources are available individually below.

- [symphonia 0.6.0](https://static.crates.io/crates/symphonia/symphonia-0.6.0.crate)
- [symphonia-bundle-flac 0.6.0](https://static.crates.io/crates/symphonia-bundle-flac/symphonia-bundle-flac-0.6.0.crate)
- [symphonia-bundle-mp3 0.6.1](https://static.crates.io/crates/symphonia-bundle-mp3/symphonia-bundle-mp3-0.6.1.crate)
- [symphonia-codec-aac 0.6.0](https://static.crates.io/crates/symphonia-codec-aac/symphonia-codec-aac-0.6.0.crate)
- [symphonia-codec-adpcm 0.6.0](https://static.crates.io/crates/symphonia-codec-adpcm/symphonia-codec-adpcm-0.6.0.crate)
- [symphonia-codec-alac 0.6.0](https://static.crates.io/crates/symphonia-codec-alac/symphonia-codec-alac-0.6.0.crate)
- [symphonia-codec-pcm 0.6.0](https://static.crates.io/crates/symphonia-codec-pcm/symphonia-codec-pcm-0.6.0.crate)
- [symphonia-codec-vorbis 0.6.0](https://static.crates.io/crates/symphonia-codec-vorbis/symphonia-codec-vorbis-0.6.0.crate)
- [symphonia-common 0.6.0](https://static.crates.io/crates/symphonia-common/symphonia-common-0.6.0.crate)
- [symphonia-core 0.6.1](https://static.crates.io/crates/symphonia-core/symphonia-core-0.6.1.crate)
- [symphonia-format-caf 0.6.0](https://static.crates.io/crates/symphonia-format-caf/symphonia-format-caf-0.6.0.crate)
- [symphonia-format-isomp4 0.6.0](https://static.crates.io/crates/symphonia-format-isomp4/symphonia-format-isomp4-0.6.0.crate)
- **symphonia-format-mkv 0.6.0** (patched, included in the source supplement)
- [symphonia-format-ogg 0.6.0](https://static.crates.io/crates/symphonia-format-ogg/symphonia-format-ogg-0.6.0.crate)
- [symphonia-format-riff 0.6.0](https://static.crates.io/crates/symphonia-format-riff/symphonia-format-riff-0.6.0.crate)
- [symphonia-metadata 0.6.0](https://static.crates.io/crates/symphonia-metadata/symphonia-metadata-0.6.0.crate)

## MIT notices

The permission and warranty terms below apply to each entry in this list. For packages that offer alternative terms we use the MIT option.

The application icon and the note in the Windows UI use artwork adapted from Music Note 2. The SVGs and license are in `scripts/icon-source/` in the source tree. Windows button glyphs are drawn using installed system fonts.

- Microsoft [Fluent System Icons](https://github.com/microsoft/fluentui-system-icons) (Music Note 2) — Copyright (c) 2020 Microsoft Corporation
- [Rust standard library](https://github.com/rust-lang/rust/blob/main/COPYRIGHT) — Copyright (c) The Rust Project Developers (see https://thanks.rust-lang.org)
- [ape-decoder 0.3.2](https://static.crates.io/crates/ape-decoder/ape-decoder-0.3.2.crate) — Copyright (c) 2026 ombs.io
- [bitflags 2.13.1](https://static.crates.io/crates/bitflags/bitflags-2.13.1.crate) — Copyright (c) 2014 The Rust Project Developers
- [block-buffer 0.10.4](https://static.crates.io/crates/block-buffer/block-buffer-0.10.4.crate) — Copyright (c) 2018-2019 The RustCrypto Project Developers
- [cfg-if 1.0.4](https://static.crates.io/crates/cfg-if/cfg-if-1.0.4.crate) — Copyright (c) 2014 Alex Crichton
- [crc32fast 1.5.0](https://static.crates.io/crates/crc32fast/crc32fast-1.5.0.crate) — Copyright (c) 2018 Sam Rijs, Alex Crichton and contributors
- [crypto-common 0.1.7](https://static.crates.io/crates/crypto-common/crypto-common-0.1.7.crate) — Copyright (c) 2021 RustCrypto Developers
- [digest 0.10.7](https://static.crates.io/crates/digest/digest-0.10.7.crate) — Copyright (c) 2017 Artyom Pavlov
- [encoding_rs 0.8.35](https://static.crates.io/crates/encoding_rs/encoding_rs-0.8.35.crate) — Copyright Mozilla Foundation
- [extended 0.1.0](https://static.crates.io/crates/extended/extended-0.1.0.crate) — Copyright 2022 Dietrich Epp
- [generic-array 0.14.7](https://static.crates.io/crates/generic-array/generic-array-0.14.7.crate) — Copyright (c) 2015 Bartłomiej Kamiński
- [lazy_static 1.5.0](https://static.crates.io/crates/lazy_static/lazy_static-1.5.0.crate) — Copyright (c) 2010 The Rust Project Developers
- [log 0.4.33](https://static.crates.io/crates/log/log-0.4.33.crate) — Copyright (c) 2014 The Rust Project Developers
- [md-5 0.10.6](https://static.crates.io/crates/md-5/md-5-0.10.6.crate) — Copyright (c) 2006-2009 Graydon Hoare · Copyright (c) 2009-2013 Mozilla Foundation · Copyright (c) 2016 Artyom Pavlov
- [num-complex 0.4.6](https://static.crates.io/crates/num-complex/num-complex-0.4.6.crate) — Copyright (c) 2014 The Rust Project Developers
- [num-integer 0.1.46](https://static.crates.io/crates/num-integer/num-integer-0.1.46.crate) — Copyright (c) 2014 The Rust Project Developers
- [num-traits 0.2.19](https://static.crates.io/crates/num-traits/num-traits-0.2.19.crate) — Copyright (c) 2014 The Rust Project Developers
- [oxideav-tta 0.0.4](https://static.crates.io/crates/oxideav-tta/oxideav-tta-0.0.4.crate) — Copyright (c) 2026 Karpelès Lab Inc.
- [primal-check 0.3.4](https://static.crates.io/crates/primal-check/primal-check-0.3.4.crate) — Copyright (c) 2014 Huon Wilson
- [regex-lite 0.1.9](https://static.crates.io/crates/regex-lite/regex-lite-0.1.9.crate) — Copyright (c) 2014 The Rust Project Developers
- [rustfft 6.4.1](https://static.crates.io/crates/rustfft/rustfft-6.4.1.crate) — Copyright (c) 2015 The RustFFT Developers
- [smallvec 1.15.2](https://static.crates.io/crates/smallvec/smallvec-1.15.2.crate) — Copyright (c) 2018 The Servo Project Developers
- [strength_reduce 0.2.4](https://static.crates.io/crates/strength_reduce/strength_reduce-0.2.4.crate) — Copyright (c) 2015 The RustFFT Developers
- [symphonia-adapter-libopus 0.3.0](https://static.crates.io/crates/symphonia-adapter-libopus/symphonia-adapter-libopus-0.3.0.crate) — Copyright (c) 2025 Austin Schey
- [transpose 0.2.3](https://static.crates.io/crates/transpose/transpose-0.2.3.crate) — Copyright (c) 2022 The transpose Developers
- [typenum 1.20.1](https://static.crates.io/crates/typenum/typenum-1.20.1.crate) — Copyright (c) 2014 Paho Lurie-Gregg
- [wavicle 0.1.0](https://static.crates.io/crates/wavicle/wavicle-0.1.0.crate) — Copyright (c) 2026 Mark

~~~text
Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
~~~

## adler2 · 0BSD

[adler2 2.0.1](https://static.crates.io/crates/adler2/adler2-2.0.1.crate)

~~~text
Copyright (C) Jonas Schievink <jonasschievink@gmail.com>

Permission to use, copy, modify, and/or distribute this software for
any purpose with or without fee is hereby granted.

THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN
AN ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT
OF OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
~~~

## bytemuck · MIT

[bytemuck 1.25.1](https://static.crates.io/crates/bytemuck/bytemuck-1.25.1.crate)

~~~text
MIT License

Copyright (c) 2019 Daniel "Lokathor" Gee.

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice (including the next paragraph) shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
~~~

## encoding_rs · WHATWG data (BSD-3-Clause)

~~~text
encoding_rs is copyright Mozilla Foundation.

Licensed under the Apache License, Version 2.0
<LICENSE-APACHE or
https://www.apache.org/licenses/LICENSE-2.0> or the MIT
license <LICENSE-MIT or https://opensource.org/licenses/MIT>,
at your option. All files in the project carrying such
notice may not be copied, modified, or distributed except
according to those terms.

This crate includes data derived from the data files supplied
with the WHATWG Encoding Standard, which, when incorporated into
source code, are licensed under the BSD 3-Clause License
<LICENSE-WHATWG>.

Test code within encoding_rs is dedicated to the Public Domain when so
designated (see the individual files for PD/CC0-dedicated sections).
~~~

~~~text
Copyright © WHATWG (Apple, Google, Mozilla, Microsoft).

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this
   list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.

3. Neither the name of the copyright holder nor the names of its
   contributors may be used to endorse or promote products derived from
   this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
~~~

## miniz_oxide · MIT

[miniz_oxide 0.9.1](https://static.crates.io/crates/miniz_oxide/miniz_oxide-0.9.1.crate)

~~~text
MIT License

Copyright 2013-2014 RAD Game Tools and Valve Software
Copyright 2010-2014 Rich Geldreich and Tenacious Software LLC
Copyright (c) 2017 Frommi
Copyright (c) 2017-2024 oyvindln

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
~~~

## rawzip · MIT

[rawzip 0.5.3](https://static.crates.io/crates/rawzip/rawzip-0.5.3.crate)

~~~text
Permission is hereby granted, free of charge, to any person obtaining a copy of
this software and associated documentation files (the "Software"), to deal in
the Software without restriction, including without limitation the rights to
use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
of the Software, and to permit persons to whom the Software is furnished to do
so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
~~~

## Opus 1.6.1 and opusic-sys · BSD-3-Clause

[opusic-sys 0.7.3](https://static.crates.io/crates/opusic-sys/opusic-sys-0.7.3.crate)

~~~text
Copyright 2001-2023 Xiph.Org, Skype Limited, Octasic,
                    Jean-Marc Valin, Timothy B. Terriberry,
                    CSIRO, Gregory Maxwell, Mark Borgerding,
                    Erik de Castro Lopo, Mozilla, Amazon

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:

- Redistributions of source code must retain the above copyright
notice, this list of conditions and the following disclaimer.

- Redistributions in binary form must reproduce the above copyright
notice, this list of conditions and the following disclaimer in the
documentation and/or other materials provided with the distribution.

- Neither the name of Internet Society, IETF or IETF Trust, nor the
names of specific contributors, may be used to endorse or promote
products derived from this software without specific prior written
permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER
OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF
LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

Opus is subject to the royalty-free patent licenses which are
specified at:

Xiph.Org Foundation:
https://datatracker.ietf.org/ipr/1524/

Microsoft Corporation:
https://datatracker.ietf.org/ipr/1914/

Broadcom Corporation:
https://datatracker.ietf.org/ipr/1526/
~~~

## Musepack · libmpcdec r475 (BSD-3-Clause)

Crystune includes a modified decoder from [Musepack](https://www.musepack.net/). The CRC implementation credits the [PNG sample code](https://www.w3.org/TR/PNG-CRCAppendix.html).

~~~text
Copyright (c) 2005-2009, The Musepack Development Team
Copyright (c) 2007-2009, The Musepack Development Team
Copyright (c) 2005, The Musepack Development Team
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are
met:

    * Redistributions of source code must retain the above copyright
      notice, this list of conditions and the following disclaimer.

    * Redistributions in binary form must reproduce the above
      copyright notice, this list of conditions and the following
      disclaimer in the documentation and/or other materials provided
      with the distribution.

    * Neither the name of the The Musepack Development Team nor the
      names of its contributors may be used to endorse or promote
      products derived from this software without specific prior
      written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
"AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
~~~

### Musepack minimax.h · LGPL-2.1-or-later

The source supplement includes the unmodified header at `core/third_party/musepack/include/mpc/minimax.h` and the full GNU Lesser General Public License version 2.1 at `core/third_party/musepack/COPYING.LESSER`. The decoder uses the short mini and absi macros from that header.

~~~text
/*
 * Musepack audio compression
 * Copyright (C) 1999-2004 Buschmann/Klemm/Piecha/Wolf
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */
~~~
