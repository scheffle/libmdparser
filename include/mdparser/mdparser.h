#pragma once

#include "stringview.h"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

//------------------------------------------------------------------------
namespace Markdown {

//------------------------------------------------------------------------
// forward
struct Text;
struct CodeSpan;
struct Emphasis;
struct StrongEmphasis;
struct Strikethrough;
struct SoftBreak;
struct HardBreak;
struct Link;
struct Image;
struct Autolink;
struct Heading;
struct Paragraph;
struct CodeBlock;
struct Blockquote;
struct ThematicBreak;
struct ListItem;
struct List;
struct Table;

//------------------------------------------------------------------------
/** An inline node. Inline nodes form the content of paragraphs, headings, table cells and
 *	similar containers.
 */
using Inline = std::variant<Text, CodeSpan, Emphasis, StrongEmphasis, Strikethrough, SoftBreak,
							HardBreak, Link, Image, Autolink>;

//------------------------------------------------------------------------
/** A block node. Blocks are the top-level elements of a document. */
using Block = std::variant<Paragraph, Heading, CodeBlock, Blockquote, ThematicBreak, List, Table>;

//------------------------------------------------------------------------
// Inline nodes

//------------------------------------------------------------------------
/** A run of literal text. */
struct Text
{
	/** The text. It keeps the owning Document's source alive. */
	StringView text;
};

//------------------------------------------------------------------------
/** An inline code span, i.e. text enclosed in backticks. */
struct CodeSpan
{
	/** The content without the backticks, split into one fragment per source line. Single-line
		spans therefore have exactly one fragment. */
	std::vector<StringView> text;
};

//------------------------------------------------------------------------
/** Emphasis, i.e. text enclosed in single `*` or `_` markers. */
struct Emphasis
{
	std::vector<Inline> children;
};

//------------------------------------------------------------------------
/** Strong emphasis, i.e. text enclosed in double `*` or `_` markers. */
struct StrongEmphasis
{
	std::vector<Inline> children;
};

//------------------------------------------------------------------------
/** Strikethrough, i.e. text enclosed in double `~` markers. */
struct Strikethrough
{
	std::vector<Inline> children;
};

//------------------------------------------------------------------------
/** A soft line break between two source lines of the same inline container.
 *
 *	It represents a regular line ending. A renderer typically treats it as a space, while plain
 *	text output usually preserves it as a newline.
 */
struct SoftBreak
{
};

//------------------------------------------------------------------------
/** A hard line break between two source lines of the same inline container.
 *
 *	A hard break comes from two or more trailing spaces or a trailing backslash on the preceding
 *	source line. A renderer typically emits an explicit line break such as `<br>`.
 */
struct HardBreak
{
};

//------------------------------------------------------------------------
/** A link, i.e. `[text](destination)`. */
struct Link
{
	/** The link destination, as written between the parentheses. */
	StringView destination;
	/** The parsed link text. */
	std::vector<Inline> children;
};

//------------------------------------------------------------------------
/** An image, i.e. `![alt](source)`. */
struct Image
{
	/** The image source, as written between the parentheses. */
	StringView source;
	/** The alternative text, as written between the brackets. */
	StringView altText;
};

//------------------------------------------------------------------------
/** An autolink, i.e. `<destination>`. Both URI and email forms are supported.
 *
 *	The destination is the raw text between the angle brackets. For email autolinks it is the bare
 *	address; consumers that need a link target should prefix it with `mailto:` when `isEmail` is
 *	true.
 */
struct Autolink
{
	/** The raw text between the angle brackets. */
	StringView destination;
	/** The text to display, equal to `destination`. */
	StringView label;
	/** True for email autolinks, false for URI autolinks. */
	bool isEmail {false};
};

//------------------------------------------------------------------------
// Block nodes

//------------------------------------------------------------------------
/** A heading, i.e. one to six leading `#` markers followed by the content. */
struct Heading
{
	/** The heading level, from 1 to 6. */
	int32_t level {0};
	std::vector<Inline> children;
};

//------------------------------------------------------------------------
/** A paragraph of inline content. */
struct Paragraph
{
	std::vector<Inline> children;
};

//------------------------------------------------------------------------
/** A fenced code block. */
struct CodeBlock
{
	/** The trimmed info string following the opening fence, for example a language name. */
	StringView language;
	/** The code content without the fences, split into one fragment per source line. Empty lines
		are preserved as empty fragments. */
	std::vector<StringView> text;
};

//------------------------------------------------------------------------
/** A blockquote, i.e. one or more lines prefixed with `>`. */
struct Blockquote
{
	/** The parsed content with the quote markers removed. */
	std::vector<Block> children;
};

//------------------------------------------------------------------------
/** A thematic break, i.e. a horizontal rule such as `---` or `***`. */
struct ThematicBreak
{
};

//------------------------------------------------------------------------
/** An item of a list. */
struct ListItem
{
	std::vector<Block> children;
	/** True if the item starts with a task list marker, i.e. `[ ]` or `[x]`. */
	bool isTask {false};
	/** True if the task list item is checked, i.e. marked with `[x]` or `[X]`. */
	bool checked {false};
};

//------------------------------------------------------------------------
/** A list of items. */
struct List
{
	/** True for an ordered list, false for an unordered one. */
	bool ordered {false};
	/** The first number of an ordered list, or 1 for an unordered list. */
	int32_t start {0};
	std::vector<ListItem> items;
};

//------------------------------------------------------------------------
/** The inline content of a single table cell. */
using TableCell = std::vector<Inline>;

/** One table body row, holding one entry per cell in source order. */
using TableRow = std::vector<TableCell>;

//------------------------------------------------------------------------
/** A table with a header row and zero or more body rows. */
struct Table
{
	/** The parsed header cell texts. */
	std::vector<StringView> headers;
	/** The body rows, each holding one entry per cell. */
	std::vector<TableRow> rows;
};

//------------------------------------------------------------------------
/** A parsed Markdown document.
 *
 *	All string views in the node tree share ownership of `source`. Copying a node therefore keeps
 *	the source buffer alive, so a copied node remains valid after the Document is destroyed. A raw
 *	`std::string_view` obtained from a node is still borrowed and must not outlive that node.
 */
class Document
{
public:
	/** Parses Markdown, taking ownership of source. */
	[[nodiscard]] static std::shared_ptr<const Document> create (std::string&& source);
	/** Parses Markdown, copying source into the returned document. */
	[[nodiscard]] static std::shared_ptr<const Document> create (std::string_view source);
	/** Parses a null-terminated string, copying it into the returned document. */
	[[nodiscard]] static std::shared_ptr<const Document> create (const char* source);

	[[nodiscard]] const std::vector<Block>& getBlocks () const { return blocks; }

	/** Creates an empty document. Prefer the create() factories. */
	Document () = default;

private:
	Document (const Document& other) = delete;
	Document (Document&& other) noexcept = delete;
	Document& operator= (const Document& other) = delete;
	Document& operator= (Document&& other) noexcept = delete;

	/** The original Markdown source that all views in `blocks` refer to. */
	std::shared_ptr<const std::string> source;
	/** The top-level block nodes of the document. */
	std::vector<Block> blocks;
};

//------------------------------------------------------------------------
} // Markdown
