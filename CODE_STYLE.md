# Inbetween code style

Follow [the mux and Skiff guide](https://github.com/j4niwzis/mux/blob/c4c43ccfda2775897bb70f40982c541888a17fd2/CODE_STYLE.md). This checklist applies its rules to Inbetween. Revisit the upstream guide when updating Skiff.

## Names and modules

- Use PascalCase for types, aliases, concepts and template parameters, including non-type parameters. Use snake_case for functions, local variables, data members, enumerators and namespaces. Keep the spelling of framework hooks required by Skiff.
- Write C++26 named modules. Keep entry points small and import their implementation. Include third-party headers only in a global module fragment when the library lacks an equivalent module.
- Use CME for dependencies. Target Clang 23 or newer. With libstdc++ use Clang 23.1.4 or newer. Explain compiler workarounds in the code and include a reduced example where practical.
- Use the language for metaprogramming. Reserve macros for APIs that require them. Prefer constexpr data and direct source data over generated code.
- Write all project text in English. Explain the reason for a decision in comments. Give commits a short subject and a body describing the problem and the change.

## Inputs and operations

- Parse external data once at the boundary. Use typed records, enums and variants. Keep unknown data opaque. Use knot for JSON and convert typed values directly without round trips through text.
- Map names to typed operations in a table inside an `*_of` function. Visit variants with overloads. Check every alternative. Avoid chains of text or type comparisons.
- Bind operations through compile-time parameters. A graph node takes a reference to a function at compile time. Its arguments identify source ports through `From<Id, T>`. Keep data in the graph and pass it to the operation by reference.
- Expose results as data. Avoid runtime function pointers and erased functions. Keep required C callbacks at the platform boundary. The upstream guide lists specific exceptions for Skiff, splice and development builds.

## Ranges and memory

- Use range concepts on the element types needed by the consumer. Avoid span parameters. Express searches and transformations as ranges algorithms and pipelines. Use range-for for effects.
- Keep conversions lazy. Use small stack buffers for streaming. Explain any contiguous copy needed by a consumer.
- Keep bytes in the type the reader needs. Use element conversions or bit_cast for a single value. Avoid reinterpret_cast, equivalent C casts and as_bytes. Document any mandatory C API cast in a narrow wrapper.

## Editor

- Compose existing Skiff widgets through their specs and parts. Share behavior between page and scene. Extend a widget using typed hooks and data.
- Keep custom nodes focused on behavior missing from the widget set. Use the existing image node to display rendered pixels.
- Run clang-format, the core and scene tests, and the web test described in the README. Check that the CLI still renders the full loop when changing the pipeline.
