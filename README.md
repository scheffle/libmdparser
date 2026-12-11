# libmdparser

`libmdparser` is a small C++23 static library that parses Markdown into a typed
block and inline AST.

It supports headings, paragraphs, blockquotes, ordered and unordered lists,
task lists, fenced code blocks, tables, and thematic breaks. Inline content
includes emphasis, strong emphasis, strikethrough, code spans, links, images,
autolinks, and soft and hard line breaks.

String values in the tree use `Markdown::StringView`, which shares ownership of
the source text. Copied nodes therefore remain valid after the document is
destroyed.

## Requirements

- C++23 compiler
- CMake 3.31 or newer

## Build and test

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build --output-on-failure
```

With multi-config generators such as Xcode, add `-C Debug` to the `ctest`
command.

## Usage

```cpp
#include "mdparser/mdparser.h"

int main ()
{
	auto document = Markdown::Document::create ("# Hello\n\nSome text.");
	for (const auto& block : document->getBlocks ())
	{
		std::visit ([] (const auto&) { /* inspect node */ }, block);
	}
}
```

## License

This library is available under the MIT License. See [LICENSE.txt](LICENSE.txt).
