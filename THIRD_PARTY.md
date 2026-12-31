# Third-party code and data

The project itself is under the MIT License, see [LICENSE](LICENSE). This file lists what this repository and the program built from it (`gwinfo/test-binaries/gwinfo`) contain from others, with the notices their licences ask for. Pass this file on together with the program.

| Part | Where | Licence |
|---|---|---|
| [Monocypher](https://monocypher.org) 4.0.2, © 2017-2020 Loup Vaillant | `gwinfo/monocypher.c`, `gwinfo/monocypher.h`, unchanged; in the program | BSD-2-Clause or CC0-1.0, used here under CC0-1.0; both texts are at the top of the files |
| Device type names from [XiaomiGateway3](https://github.com/AlexxIT/XiaomiGateway3), © 2020 AlexxIT | `gwinfo/names.h`; in the program | MIT |
| [musl](https://musl.libc.org), © 2005-2020 Rich Felker, et al. | only in the program (C library) | MIT |
| [Zig](https://ziglang.org) runtime library, © Zig contributors | only in the program (added by the compiler) | MIT |
| Maker names by MAC address from the public [IEEE list](https://standards-oui.ieee.org/) | `gwinfo/vendors.h`, made by `gwinfo/vendors.py`; in the program | public registry data |

`gwinfo/crypto.h` (MD5 and AES-128) is part of this project: a small implementation of the published algorithms, not taken from a library.

No part of the Xiaomi firmware, of zvldz's modified firmware or of the token tools is included. They are only linked to.

## MIT License
Copyright (c) 2020 AlexxIT (device type names)
Copyright © 2005-2020 Rich Felker, et al. (musl)
Copyright (c) Zig contributors (Zig runtime library)

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
