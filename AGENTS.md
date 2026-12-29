# Working on TickScope

Read [the SDK guide](docs/SDK.md) and [NVIDIA's Carbonite conventions](https://docs.omniverse.nvidia.com/kit/docs/carbonite/215.0.1/CODING.html) before changing C++. Treat this repository as a standalone library. Keep the demonstration synthetic and independent of any game code or assets.

- Use include/public/tickscope for supported interfaces, include/private for internal headers and src for implementation. Never expose private or generated paths through a target's public include directories. Adding an installed header requires updating the explicit allowlist and installed-consumer test.
- Use PascalCase types and filenames, lower camel case for functions and public fields, m_ for private fields, _ for private methods, s_ for static class data, g_ for file state, kCamelCase for constants and eCamelCase for scoped enum values. Keep bit flags as constexpr integers. Preserve published values and wire tags.
- Document every declaration, including each field, enum value, parameter, return, unit, lifetime, synchronization rule and failure mode that matters to its caller. Use Doxygen at the declaration and document file-local helpers at their definitions. Explain unusual implementation constraints without repeating the header.
- Use .clang-format with clang-format 18. Keep a blank line between function definitions. Do not allocate, block or serialize on the recording path. Maintain the barrier contract and test both instrumentation modes.
- Build both manuals and run CTest, the packaged socket check and the browser exercise before delivery. Open a pull request to main for every delivered branch and give the owner its link and test evidence. Leave merging and publishing to the owner unless explicitly requested.
