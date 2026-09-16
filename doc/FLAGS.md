Config Flags
============

Component Loading
-----------------
The main components of nchat are split into separate libraries, which by
default are built as shared libraries and dynamically loaded at run-time.
The rationale is to minimize memory usage, startup time and also build
time.

Using build config flags one can change how the internal components are
loaded.

Link internal libraries dynamically:

    HAS_DYNAMICLOAD=OFF


Link internal libraries statically:

    HAS_SHARED_LIBS=OFF


Feature Flags
=============

Enabling / Disabling Protocol Support
-------------------------------------
Protocol components are controlled by the following CMake flags. WhatsApp is
enabled by default and Signal is optional:

    HAS_DUMMY=ON
    HAS_WHATSAPP=ON
    HAS_SIGNAL=OFF

It is possible to enable / disable protocols by passing one or multiple flags
to cmake:

    mkdir -p build && cd build
    cmake -DHAS_SIGNAL=ON .. && make -s

Similarly the `make.sh` script provides options, example:

    ./make.sh --no-whatsapp build

Custom CMake Args
=================
One can pass custom arguments to CMake via the make.sh script by setting the
environment variable `NCHAT_CMAKEARGS`. Example:

    NCHAT_CMAKEARGS="-DHAS_DUMMY=OFF -DHAS_SIGNAL=ON" ./make.sh build
