#include "mdparser/mdparser.h"
#include <algorithm>
#include <cstdint>
#include <gtest/gtest.h>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

//------------------------------------------------------------------------
namespace Markdown {

//------------------------------------------------------------------------
namespace {

std::string textOf (const std::vector<Inline>& inlines)
{
	std::string result;
	for (const auto& inlineNode : inlines)
	{
		if (const auto* text = std::get_if<Text> (&inlineNode))
			result += text->text.view ();
		else if (std::holds_alternative<SoftBreak> (inlineNode) ||
				 std::holds_alternative<HardBreak> (inlineNode))
			result += '\n';
	}
	return result;
}

template<typename Container>
std::string joinViews (const Container& views, std::string_view separator = {})
{
	std::string result;
	for (std::size_t i = 0; i < views.size (); ++i)
	{
		if (i > 0)
			result += separator;
		result += views[i].view ();
	}
	return result;
}

std::shared_ptr<const Document> parseSource (const char* source)
{
	return Markdown::Document::create (std::string_view {source});
}

std::shared_ptr<const Document> parseSource (std::string_view source)
{
	return Markdown::Document::create (source);
}

std::shared_ptr<const Document> parseSource (std::string&& source)
{
	return Markdown::Document::create (std::move (source));
}

} // namespace

//------------------------------------------------------------------------
TEST (markdown, emptyInput)
{
	auto docPtr = parseSource (std::string_view {});
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;
	EXPECT_TRUE (doc.getBlocks ().empty ());
}

//------------------------------------------------------------------------
TEST (markdown, paragraph)
{
	auto docPtr = parseSource (std::string_view {"Hello world"});
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;
	ASSERT_EQ (doc.getBlocks ().size (), 1);
	EXPECT_TRUE (std::holds_alternative<Paragraph> (doc.getBlocks ()[0]));
}

//------------------------------------------------------------------------
TEST (markdown, simpleText)
{
	auto docPtr = parseSource (std::string_view {"This is a test"});
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;
	ASSERT_EQ (doc.getBlocks ().size (), 1);
	EXPECT_TRUE (std::holds_alternative<Paragraph> (doc.getBlocks ()[0]));

	// Verify the paragraph contains expected content
	const auto& para = std::get<Paragraph> (doc.getBlocks ()[0]);
	EXPECT_FALSE (para.children.empty ());
}

//------------------------------------------------------------------------
TEST (markdown, multipleLines)
{
	auto docPtr = parseSource (std::string_view {"Line 1\nLine 2"});
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;
	ASSERT_EQ (doc.getBlocks ().size (), 1);
	const auto& para = std::get<Paragraph> (doc.getBlocks ()[0]);
	ASSERT_EQ (para.children.size (), 3);
	EXPECT_EQ (std::get<Text> (para.children[0]).text, "Line 1");
	EXPECT_TRUE (std::holds_alternative<SoftBreak> (para.children[1]));
	EXPECT_EQ (std::get<Text> (para.children[2]).text, "Line 2");
}

//------------------------------------------------------------------------
TEST (markdown, multilineEmphasisSpansAfterLineBreak)
{
	auto docPtr = parseSource ("before *em\ncontinued* after");
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;
	const auto& para = std::get<Paragraph> (doc.getBlocks ()[0]);
	ASSERT_EQ (para.children.size (), 3);
	EXPECT_EQ (std::get<Text> (para.children[0]).text, "before ");
	const auto& emphasis = std::get<Emphasis> (para.children[1]);
	ASSERT_EQ (emphasis.children.size (), 3);
	EXPECT_EQ (std::get<Text> (emphasis.children[0]).text, "em");
	EXPECT_TRUE (std::holds_alternative<SoftBreak> (emphasis.children[1]));
	EXPECT_EQ (std::get<Text> (emphasis.children[2]).text, "continued");
}

//------------------------------------------------------------------------
TEST (markdown, hardBreakFromTrailingSpaces)
{
	auto docPtr = parseSource ("hard  \nbreak");
	ASSERT_NE (docPtr, nullptr);
	const auto& para = std::get<Paragraph> (docPtr->getBlocks ()[0]);
	ASSERT_EQ (para.children.size (), 3);
	EXPECT_EQ (std::get<Text> (para.children[0]).text, "hard");
	EXPECT_TRUE (std::holds_alternative<HardBreak> (para.children[1]));
	EXPECT_EQ (std::get<Text> (para.children[2]).text, "break");
}

//------------------------------------------------------------------------
TEST (markdown, hardBreakFromTrailingBackslash)
{
	auto docPtr = parseSource ("hard\\\nbreak");
	ASSERT_NE (docPtr, nullptr);
	const auto& para = std::get<Paragraph> (docPtr->getBlocks ()[0]);
	ASSERT_EQ (para.children.size (), 3);
	EXPECT_EQ (std::get<Text> (para.children[0]).text, "hard");
	EXPECT_TRUE (std::holds_alternative<HardBreak> (para.children[1]));
	EXPECT_EQ (std::get<Text> (para.children[2]).text, "break");
}

//------------------------------------------------------------------------
TEST (markdown, escapedBackslashIsNotAHardBreak)
{
	auto docPtr = parseSource ("literal\\\\\nnext");
	ASSERT_NE (docPtr, nullptr);
	const auto& para = std::get<Paragraph> (docPtr->getBlocks ()[0]);
	ASSERT_EQ (para.children.size (), 3);
	EXPECT_EQ (std::get<Text> (para.children[0]).text, "literal\\\\");
	EXPECT_TRUE (std::holds_alternative<SoftBreak> (para.children[1]));
	EXPECT_EQ (std::get<Text> (para.children[2]).text, "next");
}

//------------------------------------------------------------------------
TEST (markdown, singleTrailingSpaceIsSoftBreakAndRemoved)
{
	auto docPtr = parseSource ("soft \nnext");
	ASSERT_NE (docPtr, nullptr);
	const auto& para = std::get<Paragraph> (docPtr->getBlocks ()[0]);
	ASSERT_EQ (para.children.size (), 3);
	EXPECT_EQ (std::get<Text> (para.children[0]).text, "soft");
	EXPECT_TRUE (std::holds_alternative<SoftBreak> (para.children[1]));
	EXPECT_EQ (std::get<Text> (para.children[2]).text, "next");
}

//------------------------------------------------------------------------
TEST (markdown, trailingWhitespaceAtParagraphEndIsRemoved)
{
	auto docPtr = parseSource ("text  ");
	ASSERT_NE (docPtr, nullptr);
	const auto& para = std::get<Paragraph> (docPtr->getBlocks ()[0]);
	ASSERT_EQ (para.children.size (), 1);
	EXPECT_EQ (std::get<Text> (para.children[0]).text, "text");
}

//------------------------------------------------------------------------
TEST (markdown, hardBreakInsideEmphasis)
{
	auto docPtr = parseSource ("*em  \ncontinued*");
	ASSERT_NE (docPtr, nullptr);
	const auto& para = std::get<Paragraph> (docPtr->getBlocks ()[0]);
	ASSERT_EQ (para.children.size (), 1);
	const auto& emphasis = std::get<Emphasis> (para.children[0]);
	ASSERT_EQ (emphasis.children.size (), 3);
	EXPECT_EQ (std::get<Text> (emphasis.children[0]).text, "em");
	EXPECT_TRUE (std::holds_alternative<HardBreak> (emphasis.children[1]));
	EXPECT_EQ (std::get<Text> (emphasis.children[2]).text, "continued");
}

//------------------------------------------------------------------------
TEST (markdown, hardBreakInsideBlockquote)
{
	auto docPtr = parseSource ("> quoted  \n> next");
	ASSERT_NE (docPtr, nullptr);
	const auto& quote = std::get<Blockquote> (docPtr->getBlocks ()[0]);
	const auto& para = std::get<Paragraph> (quote.children[0]);
	ASSERT_EQ (para.children.size (), 3);
	EXPECT_EQ (std::get<Text> (para.children[0]).text, "quoted");
	EXPECT_TRUE (std::holds_alternative<HardBreak> (para.children[1]));
	EXPECT_EQ (std::get<Text> (para.children[2]).text, "next");
}

//------------------------------------------------------------------------
TEST (markdown, hardBreakInsideListItem)
{
	auto docPtr = parseSource ("- item  \n  next");
	ASSERT_NE (docPtr, nullptr);
	const auto& list = std::get<List> (docPtr->getBlocks ()[0]);
	const auto& para = std::get<Paragraph> (list.items[0].children[0]);
	ASSERT_EQ (para.children.size (), 3);
	EXPECT_EQ (std::get<Text> (para.children[0]).text, "item");
	EXPECT_TRUE (std::holds_alternative<HardBreak> (para.children[1]));
	EXPECT_EQ (std::get<Text> (para.children[2]).text, "next");
}

//------------------------------------------------------------------------
TEST (markdown, multilineCodeSpanKeepsLineFragments)
{
	auto docPtr = parseSource ("`a\nb`");
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;
	const auto& para = std::get<Paragraph> (doc.getBlocks ()[0]);
	ASSERT_EQ (para.children.size (), 1);
	const auto& code = std::get<CodeSpan> (para.children[0]);
	ASSERT_EQ (code.text.size (), 2);
	EXPECT_EQ (code.text[0], "a");
	EXPECT_EQ (code.text[1], "b");
}

//------------------------------------------------------------------------
TEST (markdown, stringViewSourceIsCopied)
{
	std::string source = "Hello world";
	auto docPtr = parseSource (std::string_view {source});
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;
	source = "Changed";

	ASSERT_EQ (doc.getBlocks ().size (), 1);
	const auto& para = std::get<Paragraph> (doc.getBlocks ()[0]);
	ASSERT_EQ (para.children.size (), 1);
	EXPECT_EQ (std::get<Text> (para.children[0]).text, "Hello world");
}

//------------------------------------------------------------------------
TEST (markdown, crlfLineEndings)
{
	auto docPtr = parseSource ("Line 1\r\nLine 2\r\n");
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;

	ASSERT_EQ (doc.getBlocks ().size (), 1);
	const auto& para = std::get<Paragraph> (doc.getBlocks ()[0]);
	EXPECT_EQ (textOf (para.children), "Line 1\nLine 2");
}

//------------------------------------------------------------------------
TEST (markdown, trailingNewlineDoesNotCreateEmptyLine)
{
	auto docPtr = parseSource ("Only line\n");
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;
	ASSERT_EQ (doc.getBlocks ().size (), 1);
	EXPECT_EQ (textOf (std::get<Paragraph> (doc.getBlocks ()[0]).children), "Only line");
}

//------------------------------------------------------------------------
TEST (markdown, thematicBreaks)
{
	for (const char* source : {"***", "---", "___", "* * *", "- - -"})
	{
		auto docPtr = parseSource (source);
		ASSERT_NE (docPtr, nullptr);
		const auto& doc = *docPtr;
		ASSERT_EQ (doc.getBlocks ().size (), 1) << source;
		EXPECT_TRUE (std::holds_alternative<ThematicBreak> (doc.getBlocks ()[0])) << source;
	}
}

//------------------------------------------------------------------------
TEST (markdown, nonThematicBreaks)
{
	for (const char* source : {"**", "*-*", "- -"})
	{
		auto docPtr = parseSource (source);
		ASSERT_NE (docPtr, nullptr);
		const auto& doc = *docPtr;
		for (const auto& block : doc.getBlocks ())
			EXPECT_FALSE (std::holds_alternative<ThematicBreak> (block)) << source;
	}
}

//------------------------------------------------------------------------
TEST (markdown, headings)
{
	{
		auto docPtr = parseSource ("## Heading   ");
		ASSERT_NE (docPtr, nullptr);
		const auto& doc = *docPtr;
		ASSERT_EQ (doc.getBlocks ().size (), 1);
		const auto& heading = std::get<Heading> (doc.getBlocks ()[0]);
		EXPECT_EQ (heading.level, 2);
		EXPECT_EQ (textOf (heading.children), "Heading");
	}

	{
		auto docPtr = parseSource ("###### Six");
		ASSERT_NE (docPtr, nullptr);
		const auto& doc = *docPtr;
		ASSERT_EQ (doc.getBlocks ().size (), 1);
		const auto& heading = std::get<Heading> (doc.getBlocks ()[0]);
		EXPECT_EQ (heading.level, 6);
		EXPECT_EQ (textOf (heading.children), "Six");
	}

	for (const char* source : {"#", "#NoSpace", "####### TooMany"})
	{
		auto docPtr = parseSource (source);
		ASSERT_NE (docPtr, nullptr);
		const auto& doc = *docPtr;
		for (const auto& block : doc.getBlocks ())
			EXPECT_FALSE (std::holds_alternative<Heading> (block)) << source;
	}
}

//------------------------------------------------------------------------
TEST (markdown, emptyCodeBlock)
{
	auto docPtr = parseSource ("```\n```");
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;

	ASSERT_EQ (doc.getBlocks ().size (), 1);
	const auto& code = std::get<CodeBlock> (doc.getBlocks ()[0]);
	EXPECT_TRUE (code.language.empty ());
	EXPECT_TRUE (code.text.empty ());
}

//------------------------------------------------------------------------
TEST (markdown, tildeCodeBlock)
{
	auto docPtr = parseSource ("~~~ cpp\nint x;\n~~~");
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;

	ASSERT_EQ (doc.getBlocks ().size (), 1);
	const auto& code = std::get<CodeBlock> (doc.getBlocks ()[0]);
	EXPECT_EQ (code.language, "cpp");
	EXPECT_EQ (joinViews (code.text, "\n"), "int x;");
}

//------------------------------------------------------------------------
TEST (markdown, codeBlockWithoutClosingFence)
{
	auto docPtr = parseSource ("```cpp\nint x;\nint y;");
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;

	ASSERT_EQ (doc.getBlocks ().size (), 1);
	const auto& code = std::get<CodeBlock> (doc.getBlocks ()[0]);
	EXPECT_EQ (code.language, "cpp");
	ASSERT_EQ (code.text.size (), 2);
	EXPECT_EQ (code.text[0], "int x;");
	EXPECT_EQ (code.text[1], "int y;");
	EXPECT_EQ (joinViews (code.text, "\n"), "int x;\nint y;");
}

//------------------------------------------------------------------------
TEST (markdown, codeBlockClosingFenceCanBeLonger)
{
	auto docPtr = parseSource ("```\ncode\n`````");
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;

	ASSERT_EQ (doc.getBlocks ().size (), 1);
	const auto& code = std::get<CodeBlock> (doc.getBlocks ()[0]);
	EXPECT_EQ (joinViews (code.text, "\n"), "code");
}

//------------------------------------------------------------------------
TEST (markdown, shortFencesFallThroughToParagraphs)
{
	for (const char* source : {"`", "``", "`xy`"})
	{
		auto docPtr = parseSource (source);
		ASSERT_NE (docPtr, nullptr);
		const auto& doc = *docPtr;
		ASSERT_EQ (doc.getBlocks ().size (), 1) << source;
		EXPECT_TRUE (std::holds_alternative<Paragraph> (doc.getBlocks ()[0])) << source;
	}
}

//------------------------------------------------------------------------
TEST (markdown, tables)
{
	auto docPtr = parseSource ("| a | b |\n|:--|--:|\n| c | d |\n| e |\n\nAfter");
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;

	ASSERT_EQ (doc.getBlocks ().size (), 2);
	const auto& table = std::get<Table> (doc.getBlocks ()[0]);
	ASSERT_EQ (table.headers.size (), 2);
	EXPECT_EQ (table.headers[0], "a");
	EXPECT_EQ (table.headers[1], "b");
	ASSERT_EQ (table.rows.size (), 2);
	ASSERT_EQ (table.rows[0].size (), 2);
	EXPECT_EQ (textOf (table.rows[0][0]), "c");
	EXPECT_EQ (textOf (table.rows[0][1]), "d");
	ASSERT_EQ (table.rows[1].size (), 1);
	EXPECT_EQ (textOf (table.rows[1][0]), "e");
	EXPECT_EQ (textOf (std::get<Paragraph> (doc.getBlocks ()[1]).children), "After");
}

//------------------------------------------------------------------------
TEST (markdown, tableWithoutRows)
{
	auto docPtr = parseSource ("|\n---");
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;

	ASSERT_EQ (doc.getBlocks ().size (), 1);
	const auto& table = std::get<Table> (doc.getBlocks ()[0]);
	EXPECT_TRUE (table.headers.empty ());
	EXPECT_TRUE (table.rows.empty ());
}

//------------------------------------------------------------------------
TEST (markdown, tableRowsWithEmptyCells)
{
	auto docPtr = parseSource ("a|b\n---|---\nc||d|");
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;

	ASSERT_EQ (doc.getBlocks ().size (), 1);
	const auto& table = std::get<Table> (doc.getBlocks ()[0]);
	ASSERT_EQ (table.headers.size (), 2);
	ASSERT_EQ (table.rows.size (), 1);
	ASSERT_EQ (table.rows[0].size (), 3);
	EXPECT_EQ (textOf (table.rows[0][0]), "c");
	EXPECT_TRUE (table.rows[0][1].empty ());
	EXPECT_EQ (textOf (table.rows[0][2]), "d");
}

//------------------------------------------------------------------------
TEST (markdown, tableRowsKeepCellsSeparate)
{
	auto docPtr = parseSource ("h1|h2\n---|---\n*a*|b");
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;

	ASSERT_EQ (doc.getBlocks ().size (), 1);
	const auto& table = std::get<Table> (doc.getBlocks ()[0]);
	ASSERT_EQ (table.rows.size (), 1);
	ASSERT_EQ (table.rows[0].size (), 2);
	ASSERT_EQ (table.rows[0][0].size (), 1);
	EXPECT_TRUE (std::holds_alternative<Emphasis> (table.rows[0][0][0]));
	EXPECT_EQ (textOf (table.rows[0][1]), "b");
}

//------------------------------------------------------------------------
TEST (markdown, invalidTableSeparatorsFallThroughToParagraphs)
{
	for (const char* source : {"a|b\nplain", "a|b\nx-y", "a|b\n| |"})
	{
		auto docPtr = parseSource (source);
		ASSERT_NE (docPtr, nullptr);
		const auto& doc = *docPtr;
		ASSERT_EQ (doc.getBlocks ().size (), 1) << source;
		EXPECT_TRUE (std::holds_alternative<Paragraph> (doc.getBlocks ()[0])) << source;
	}
}

//------------------------------------------------------------------------
TEST (markdown, blockquotes)
{
	auto docPtr = parseSource ("> quote\n> line");
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;

	ASSERT_EQ (doc.getBlocks ().size (), 1);
	const auto& quote = std::get<Blockquote> (doc.getBlocks ()[0]);
	ASSERT_EQ (quote.children.size (), 1);
	EXPECT_EQ (textOf (std::get<Paragraph> (quote.children[0]).children), "quote\nline");
}

//------------------------------------------------------------------------
TEST (markdown, blockquoteWithEmptyQuotedLine)
{
	auto docPtr = parseSource ("> first\n>\n> third");
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;

	ASSERT_EQ (doc.getBlocks ().size (), 1);
	const auto& quote = std::get<Blockquote> (doc.getBlocks ()[0]);
	ASSERT_EQ (quote.children.size (), 2);
	EXPECT_EQ (textOf (std::get<Paragraph> (quote.children[0]).children), "first");
	EXPECT_EQ (textOf (std::get<Paragraph> (quote.children[1]).children), "third");
}

//------------------------------------------------------------------------
TEST (markdown, blockquoteContinuesAcrossBlankLine)
{
	auto docPtr = parseSource ("> first\n\n> second");
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;

	ASSERT_EQ (doc.getBlocks ().size (), 1);
	const auto& quote = std::get<Blockquote> (doc.getBlocks ()[0]);
	ASSERT_EQ (quote.children.size (), 2);
}

//------------------------------------------------------------------------
TEST (markdown, blockquoteStopsAtBlankLineFollowedByText)
{
	auto docPtr = parseSource ("> first\n\nplain");
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;

	ASSERT_EQ (doc.getBlocks ().size (), 2);
	ASSERT_TRUE (std::holds_alternative<Blockquote> (doc.getBlocks ()[0]));
	ASSERT_TRUE (std::holds_alternative<Paragraph> (doc.getBlocks ()[1]));
	EXPECT_EQ (textOf (std::get<Paragraph> (doc.getBlocks ()[1]).children), "plain");
}

//------------------------------------------------------------------------
TEST (markdown, blockquoteWithoutSpaceAfterMarker)
{
	auto docPtr = parseSource (">no space");
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;

	ASSERT_EQ (doc.getBlocks ().size (), 1);
	const auto& quote = std::get<Blockquote> (doc.getBlocks ()[0]);
	ASSERT_EQ (quote.children.size (), 1);
	EXPECT_EQ (textOf (std::get<Paragraph> (quote.children[0]).children), "no space");
}

//------------------------------------------------------------------------
TEST (markdown, nestedBlockquote)
{
	auto docPtr = parseSource ("> > nested");
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;

	ASSERT_EQ (doc.getBlocks ().size (), 1);
	const auto& quote = std::get<Blockquote> (doc.getBlocks ()[0]);
	ASSERT_EQ (quote.children.size (), 1);
	const auto& inner = std::get<Blockquote> (quote.children[0]);
	ASSERT_EQ (inner.children.size (), 1);
	EXPECT_EQ (textOf (std::get<Paragraph> (inner.children[0]).children), "nested");
}

//------------------------------------------------------------------------
TEST (markdown, blockquoteWithWhitespaceOnlyLine)
{
	auto docPtr = parseSource ("> first\n   \n> third");
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;

	ASSERT_EQ (doc.getBlocks ().size (), 1);
	const auto& quote = std::get<Blockquote> (doc.getBlocks ()[0]);
	ASSERT_EQ (quote.children.size (), 2);
	EXPECT_EQ (textOf (std::get<Paragraph> (quote.children[0]).children), "first");
	EXPECT_EQ (textOf (std::get<Paragraph> (quote.children[1]).children), "third");
}

//------------------------------------------------------------------------
TEST (markdown, blockquoteLazyContinuation)
{
	auto docPtr = parseSource ("> quoted\nlazy continuation");
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;

	ASSERT_EQ (doc.getBlocks ().size (), 1);
	const auto& quote = std::get<Blockquote> (doc.getBlocks ()[0]);
	ASSERT_EQ (quote.children.size (), 1);
	EXPECT_EQ (textOf (std::get<Paragraph> (quote.children[0]).children),
			   "quoted\nlazy continuation");
}

//------------------------------------------------------------------------
TEST (markdown, blockquoteLazyContinuationStopsAtBlock)
{
	auto docPtr = parseSource ("> quoted\n# heading");
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;

	ASSERT_EQ (doc.getBlocks ().size (), 2);
	ASSERT_TRUE (std::holds_alternative<Blockquote> (doc.getBlocks ()[0]));
	EXPECT_TRUE (std::holds_alternative<Heading> (doc.getBlocks ()[1]));
}

//------------------------------------------------------------------------
TEST (markdown, whitespaceOnlyLinesAreIgnored)
{
	auto docPtr = parseSource ("   \n\t\n");
	ASSERT_NE (docPtr, nullptr);
	EXPECT_TRUE (docPtr->getBlocks ().empty ());
}

//------------------------------------------------------------------------
TEST (markdown, deeplyNestedBlockquotesAreBounded)
{
	std::string source;
	for (int i = 0; i < 5000; ++i)
		source += "> ";
	source += "deep";

	auto docPtr = parseSource (std::move (source));
	ASSERT_NE (docPtr, nullptr);
	ASSERT_EQ (docPtr->getBlocks ().size (), 1);

	const Block* block = &docPtr->getBlocks ()[0];
	std::size_t depth = 0;
	while (std::holds_alternative<Blockquote> (*block))
	{
		const auto& quote = std::get<Blockquote> (*block);
		++depth;
		if (quote.children.empty ())
			break;
		block = &quote.children[0];
	}

	EXPECT_GT (depth, 0u);
	EXPECT_LT (depth, 100u);
}

//------------------------------------------------------------------------
TEST (markdown, manyUnmatchedDelimiters)
{
	const std::string brackets (20000, '[');
	const std::string angles (20000, '<');
	std::string source = brackets + '\n' + angles;

	auto docPtr = parseSource (std::move (source));
	ASSERT_NE (docPtr, nullptr);
	ASSERT_EQ (docPtr->getBlocks ().size (), 1);

	const auto& para = std::get<Paragraph> (docPtr->getBlocks ()[0]);
	EXPECT_EQ (textOf (para.children), brackets + '\n' + angles);
}

//------------------------------------------------------------------------
TEST (markdown, unorderedListMarkers)
{
	for (const char* source : {"- dash", "+ plus", "* star"})
	{
		auto docPtr = parseSource (source);
		ASSERT_NE (docPtr, nullptr);
		const auto& doc = *docPtr;
		ASSERT_EQ (doc.getBlocks ().size (), 1) << source;
		const auto& list = std::get<List> (doc.getBlocks ()[0]);
		EXPECT_FALSE (list.ordered) << source;
		EXPECT_EQ (list.start, 1);
		ASSERT_EQ (list.items.size (), 1);
	}
}

//------------------------------------------------------------------------
TEST (markdown, listContinuationLinesBelongToItem)
{
	auto docPtr = parseSource ("- item\n  continued\n    more");
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;

	ASSERT_EQ (doc.getBlocks ().size (), 1);
	const auto& list = std::get<List> (doc.getBlocks ()[0]);
	ASSERT_EQ (list.items.size (), 1);
	ASSERT_EQ (list.items[0].children.size (), 1);
	const auto& para = std::get<Paragraph> (list.items[0].children[0]);
	EXPECT_EQ (textOf (para.children), "item\ncontinued\nmore");
}

//------------------------------------------------------------------------
TEST (markdown, listBlankLineKeepsIndentedParagraph)
{
	auto docPtr = parseSource ("- item\n\n  second paragraph");
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;

	ASSERT_EQ (doc.getBlocks ().size (), 1);
	const auto& list = std::get<List> (doc.getBlocks ()[0]);
	ASSERT_EQ (list.items.size (), 1);
	ASSERT_EQ (list.items[0].children.size (), 2);
	EXPECT_EQ (textOf (std::get<Paragraph> (list.items[0].children[1]).children),
			   "second paragraph");
}

//------------------------------------------------------------------------
TEST (markdown, nestedListBecomesChildOfItem)
{
	auto docPtr = parseSource ("- parent\n  - child");
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;

	ASSERT_EQ (doc.getBlocks ().size (), 1);
	const auto& list = std::get<List> (doc.getBlocks ()[0]);
	ASSERT_EQ (list.items.size (), 1);
	const auto& item = list.items[0];
	ASSERT_EQ (item.children.size (), 2);
	EXPECT_TRUE (std::holds_alternative<Paragraph> (item.children[0]));
	ASSERT_TRUE (std::holds_alternative<List> (item.children[1]));
	const auto& nested = std::get<List> (item.children[1]);
	ASSERT_EQ (nested.items.size (), 1);
	EXPECT_EQ (textOf (std::get<Paragraph> (nested.items[0].children[0]).children), "child");
}

//------------------------------------------------------------------------
TEST (markdown, orderedLists)
{
	{
		auto docPtr = parseSource ("3. three\n4. four");
		ASSERT_NE (docPtr, nullptr);
		const auto& doc = *docPtr;
		ASSERT_EQ (doc.getBlocks ().size (), 1);
		const auto& list = std::get<List> (doc.getBlocks ()[0]);
		EXPECT_TRUE (list.ordered);
		EXPECT_EQ (list.start, 3);
		EXPECT_EQ (list.items.size (), 2);
	}

	{
		auto docPtr = parseSource ("5) five");
		ASSERT_NE (docPtr, nullptr);
		const auto& doc = *docPtr;
		ASSERT_EQ (doc.getBlocks ().size (), 1);
		const auto& list = std::get<List> (doc.getBlocks ()[0]);
		EXPECT_TRUE (list.ordered);
		EXPECT_EQ (list.start, 5);
	}
}

//------------------------------------------------------------------------
TEST (markdown, taskListItems)
{
	auto docPtr = parseSource ("- [ ] todo\n- [x] done\n- [X] also");
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;

	ASSERT_EQ (doc.getBlocks ().size (), 1);
	const auto& list = std::get<List> (doc.getBlocks ()[0]);
	ASSERT_EQ (list.items.size (), 3);
	EXPECT_TRUE (list.items[0].isTask);
	EXPECT_FALSE (list.items[0].checked);
	EXPECT_TRUE (list.items[1].isTask);
	EXPECT_TRUE (list.items[1].checked);
	EXPECT_TRUE (list.items[2].isTask);
	EXPECT_TRUE (list.items[2].checked);
}

//------------------------------------------------------------------------
TEST (markdown, taskListEdgeCases)
{
	{
		auto docPtr = parseSource ("- [ ]");
		ASSERT_NE (docPtr, nullptr);
		const auto& doc = *docPtr;
		ASSERT_EQ (doc.getBlocks ().size (), 1);
		const auto& list = std::get<List> (doc.getBlocks ()[0]);
		ASSERT_EQ (list.items.size (), 1);
		EXPECT_TRUE (list.items[0].isTask);
		EXPECT_TRUE (list.items[0].children.empty () ||
					 std::get<Paragraph> (list.items[0].children[0]).children.empty ());
	}

	{
		auto docPtr = parseSource ("- [x");
		ASSERT_NE (docPtr, nullptr);
		const auto& doc = *docPtr;
		ASSERT_EQ (doc.getBlocks ().size (), 1);
		const auto& list = std::get<List> (doc.getBlocks ()[0]);
		ASSERT_EQ (list.items.size (), 1);
		EXPECT_FALSE (list.items[0].isTask);
	}
}

//------------------------------------------------------------------------
TEST (markdown, taskListRequiresValidMarker)
{
	auto docPtr = parseSource ("- [link] text\n- [] empty\n- [ ] todo\n- [x] done");
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;

	ASSERT_EQ (doc.getBlocks ().size (), 1);
	const auto& list = std::get<List> (doc.getBlocks ()[0]);
	ASSERT_EQ (list.items.size (), 4);

	EXPECT_FALSE (list.items[0].isTask);
	EXPECT_EQ (textOf (std::get<Paragraph> (list.items[0].children[0]).children), "[link] text");

	EXPECT_FALSE (list.items[1].isTask);
	EXPECT_EQ (textOf (std::get<Paragraph> (list.items[1].children[0]).children), "[] empty");

	EXPECT_TRUE (list.items[2].isTask);
	EXPECT_FALSE (list.items[2].checked);
	EXPECT_EQ (textOf (std::get<Paragraph> (list.items[2].children[0]).children), "todo");

	EXPECT_TRUE (list.items[3].isTask);
	EXPECT_TRUE (list.items[3].checked);
	EXPECT_EQ (textOf (std::get<Paragraph> (list.items[3].children[0]).children), "done");
}

//------------------------------------------------------------------------
TEST (markdown, listStopsBeforeParagraph)
{
	auto docPtr = parseSource ("- item\nplain");
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;

	ASSERT_EQ (doc.getBlocks ().size (), 2);
	EXPECT_TRUE (std::holds_alternative<List> (doc.getBlocks ()[0]));
	EXPECT_EQ (textOf (std::get<Paragraph> (doc.getBlocks ()[1]).children), "plain");
}

//------------------------------------------------------------------------
TEST (markdown, inlineCodeSpans)
{
	{
		auto docPtr = parseSource ("`code`");
		ASSERT_NE (docPtr, nullptr);
		const auto& doc = *docPtr;
		const auto& para = std::get<Paragraph> (doc.getBlocks ()[0]);
		ASSERT_EQ (para.children.size (), 1);
		EXPECT_EQ (joinViews (std::get<CodeSpan> (para.children[0]).text), "code");
	}

	{
		auto docPtr = parseSource ("x ``a`b``");
		ASSERT_NE (docPtr, nullptr);
		const auto& doc = *docPtr;
		const auto& para = std::get<Paragraph> (doc.getBlocks ()[0]);
		ASSERT_EQ (para.children.size (), 2);
		EXPECT_EQ (joinViews (std::get<CodeSpan> (para.children[1]).text), "a`b");
	}

	{
		auto docPtr = parseSource ("abc `unclosed");
		ASSERT_NE (docPtr, nullptr);
		const auto& doc = *docPtr;
		const auto& para = std::get<Paragraph> (doc.getBlocks ()[0]);
		EXPECT_EQ (textOf (para.children), "abc `unclosed");
	}
}

//------------------------------------------------------------------------
TEST (markdown, inlineEmphasis)
{
	{
		auto docPtr = parseSource ("*em*");
		ASSERT_NE (docPtr, nullptr);
		const auto& doc = *docPtr;
		const auto& para = std::get<Paragraph> (doc.getBlocks ()[0]);
		ASSERT_EQ (para.children.size (), 1);
		EXPECT_TRUE (std::holds_alternative<Emphasis> (para.children[0]));
	}

	{
		auto docPtr = parseSource ("_em_");
		ASSERT_NE (docPtr, nullptr);
		const auto& doc = *docPtr;
		const auto& para = std::get<Paragraph> (doc.getBlocks ()[0]);
		ASSERT_EQ (para.children.size (), 1);
		EXPECT_TRUE (std::holds_alternative<Emphasis> (para.children[0]));
	}

	for (const char* source : {"**strong**", "__strong__"})
	{
		auto docPtr = parseSource (source);
		ASSERT_NE (docPtr, nullptr);
		const auto& doc = *docPtr;
		const auto& para = std::get<Paragraph> (doc.getBlocks ()[0]);
		ASSERT_EQ (para.children.size (), 1) << source;
		EXPECT_TRUE (std::holds_alternative<StrongEmphasis> (para.children[0])) << source;
	}

	{
		auto docPtr = parseSource ("x ~~strike~~");
		ASSERT_NE (docPtr, nullptr);
		const auto& doc = *docPtr;
		const auto& para = std::get<Paragraph> (doc.getBlocks ()[0]);
		ASSERT_EQ (para.children.size (), 2);
		EXPECT_TRUE (std::holds_alternative<Strikethrough> (para.children[1]));
	}
}

//------------------------------------------------------------------------
TEST (markdown, inlineEmphasisEdgeCases)
{
	{
		auto docPtr = parseSource ("~single~");
		ASSERT_NE (docPtr, nullptr);
		const auto& doc = *docPtr;
		const auto& para = std::get<Paragraph> (doc.getBlocks ()[0]);
		EXPECT_EQ (textOf (para.children), "~single~");
	}

	{
		auto docPtr = parseSource ("a * b");
		ASSERT_NE (docPtr, nullptr);
		const auto& doc = *docPtr;
		const auto& para = std::get<Paragraph> (doc.getBlocks ()[0]);
		EXPECT_EQ (textOf (para.children), "a * b");
	}

	{
		// CommonMark: the leftover leading '*' is literal text.
		auto docPtr = parseSource ("**x*");
		ASSERT_NE (docPtr, nullptr);
		const auto& doc = *docPtr;
		const auto& para = std::get<Paragraph> (doc.getBlocks ()[0]);
		ASSERT_EQ (para.children.size (), 2);
		EXPECT_EQ (std::get<Text> (para.children[0]).text, "*");
		EXPECT_TRUE (std::holds_alternative<Emphasis> (para.children[1]));
	}

	{
		auto docPtr = parseSource ("~~");
		ASSERT_NE (docPtr, nullptr);
		const auto& doc = *docPtr;
		const auto& para = std::get<Paragraph> (doc.getBlocks ()[0]);
		EXPECT_EQ (textOf (para.children), "~~");
	}

	{
		auto docPtr = parseSource ("*");
		ASSERT_NE (docPtr, nullptr);
		const auto& doc = *docPtr;
		const auto& para = std::get<Paragraph> (doc.getBlocks ()[0]);
		EXPECT_EQ (textOf (para.children), "*");
	}
}

//------------------------------------------------------------------------
TEST (markdown, strikethroughAtLineStart)
{
	auto docPtr = parseSource ("~~strike~~");
	ASSERT_NE (docPtr, nullptr);
	const auto& para = std::get<Paragraph> (docPtr->getBlocks ()[0]);
	ASSERT_EQ (para.children.size (), 1);
	EXPECT_TRUE (std::holds_alternative<Strikethrough> (para.children[0]));
}

//------------------------------------------------------------------------
TEST (markdown, doubleTildeTextIsNotAFence)
{
	auto docPtr = parseSource ("~~not a fence~~");
	ASSERT_NE (docPtr, nullptr);
	const auto& para = std::get<Paragraph> (docPtr->getBlocks ()[0]);
	ASSERT_EQ (para.children.size (), 1);
	EXPECT_TRUE (std::holds_alternative<Strikethrough> (para.children[0]));
}

//------------------------------------------------------------------------
TEST (markdown, emphasisDelimiterRuns)
{
	{
		// An outer single run wraps a nested strong run.
		auto docPtr = parseSource ("*foo **bar** baz*");
		ASSERT_NE (docPtr, nullptr);
		const auto& para = std::get<Paragraph> (docPtr->getBlocks ()[0]);
		ASSERT_EQ (para.children.size (), 1);
		const auto& outer = std::get<Emphasis> (para.children[0]);
		ASSERT_EQ (outer.children.size (), 3);
		EXPECT_EQ (std::get<Text> (outer.children[0]).text, "foo ");
		EXPECT_TRUE (std::holds_alternative<StrongEmphasis> (outer.children[1]));
		EXPECT_EQ (std::get<Text> (outer.children[2]).text, " baz");
	}

	{
		// Three markers become emphasis wrapping strong.
		auto docPtr = parseSource ("***strong em***");
		ASSERT_NE (docPtr, nullptr);
		const auto& para = std::get<Paragraph> (docPtr->getBlocks ()[0]);
		ASSERT_EQ (para.children.size (), 1);
		const auto& outer = std::get<Emphasis> (para.children[0]);
		ASSERT_EQ (outer.children.size (), 1);
		EXPECT_TRUE (std::holds_alternative<StrongEmphasis> (outer.children[0]));
	}
}

//------------------------------------------------------------------------
TEST (markdown, intrawordUnderscoresStayLiteral)
{
	auto docPtr = parseSource ("foo_bar_baz");
	ASSERT_NE (docPtr, nullptr);
	const auto& para = std::get<Paragraph> (docPtr->getBlocks ()[0]);
	EXPECT_EQ (textOf (para.children), "foo_bar_baz");
	EXPECT_TRUE (std::all_of (para.children.begin (), para.children.end (),
							  [] (const Inline& node)
							  { return std::holds_alternative<Text> (node); }));
}

//------------------------------------------------------------------------
TEST (markdown, inlineLinks)
{
	auto docPtr = parseSource ("[text](url)");
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;

	const auto& para = std::get<Paragraph> (doc.getBlocks ()[0]);
	ASSERT_EQ (para.children.size (), 1);
	const auto& link = std::get<Link> (para.children[0]);
	EXPECT_EQ (link.destination, "url");
	EXPECT_EQ (textOf (link.children), "text");
}

//------------------------------------------------------------------------
TEST (markdown, inlineLinkWithEmphasis)
{
	auto docPtr = parseSource ("[*em*](url)");
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;

	const auto& para = std::get<Paragraph> (doc.getBlocks ()[0]);
	ASSERT_EQ (para.children.size (), 1);
	const auto& link = std::get<Link> (para.children[0]);
	ASSERT_EQ (link.children.size (), 1);
	EXPECT_TRUE (std::holds_alternative<Emphasis> (link.children[0]));
}

//------------------------------------------------------------------------
TEST (markdown, invalidLinksFallThroughToText)
{
	for (const char* source : {"[text", "[text]x", "[text](url"})
	{
		auto docPtr = parseSource (source);
		ASSERT_NE (docPtr, nullptr);
		const auto& doc = *docPtr;
		const auto& para = std::get<Paragraph> (doc.getBlocks ()[0]);
		EXPECT_EQ (textOf (para.children), source) << source;
	}
}

//------------------------------------------------------------------------
TEST (markdown, inlineImages)
{
	auto docPtr = parseSource ("![alt](src)");
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;

	const auto& para = std::get<Paragraph> (doc.getBlocks ()[0]);
	ASSERT_EQ (para.children.size (), 1);
	const auto& image = std::get<Image> (para.children[0]);
	EXPECT_EQ (image.source, "src");
	EXPECT_EQ (image.altText, "alt");
}

//------------------------------------------------------------------------
TEST (markdown, invalidImagesFallThroughToText)
{
	for (const char* source : {"![alt", "![alt]x", "![alt](src"})
	{
		auto docPtr = parseSource (source);
		ASSERT_NE (docPtr, nullptr);
		const auto& doc = *docPtr;
		const auto& para = std::get<Paragraph> (doc.getBlocks ()[0]);
		EXPECT_EQ (textOf (para.children), source) << source;
	}
}

//------------------------------------------------------------------------
TEST (markdown, plainExclamationMark)
{
	auto docPtr = parseSource ("hello!");
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;
	const auto& para = std::get<Paragraph> (doc.getBlocks ()[0]);
	EXPECT_EQ (textOf (para.children), "hello!");
}

//------------------------------------------------------------------------
TEST (markdown, uriAutolinks)
{
	auto docPtr = parseSource ("see <https://example.com> now");
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;

	const auto& para = std::get<Paragraph> (doc.getBlocks ()[0]);
	ASSERT_EQ (para.children.size (), 3);
	EXPECT_EQ (std::get<Text> (para.children[0]).text, "see ");
	const auto& autolink = std::get<Autolink> (para.children[1]);
	EXPECT_EQ (autolink.destination, "https://example.com");
	EXPECT_EQ (autolink.label, "https://example.com");
	EXPECT_FALSE (autolink.isEmail);
	EXPECT_EQ (std::get<Text> (para.children[2]).text, " now");
}

//------------------------------------------------------------------------
TEST (markdown, uriAutolinkSchemes)
{
	for (const char* source : {"<mailto:foo@example.com>", "<a+b:xyz>", "<a1:xyz>"})
	{
		auto docPtr = parseSource (source);
		ASSERT_NE (docPtr, nullptr);
		const auto& doc = *docPtr;
		const auto& para = std::get<Paragraph> (doc.getBlocks ()[0]);
		ASSERT_EQ (para.children.size (), 1) << source;
		const auto& autolink = std::get<Autolink> (para.children[0]);
		EXPECT_FALSE (autolink.isEmail) << source;
		std::string_view view {source};
		EXPECT_EQ (autolink.destination, view.substr (1, view.size () - 2)) << source;
	}
}

//------------------------------------------------------------------------
TEST (markdown, emailAutolinks)
{
	auto docPtr = parseSource ("<foo@example.com>");
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;

	const auto& para = std::get<Paragraph> (doc.getBlocks ()[0]);
	ASSERT_EQ (para.children.size (), 1);
	const auto& autolink = std::get<Autolink> (para.children[0]);
	EXPECT_EQ (autolink.destination, "foo@example.com");
	EXPECT_EQ (autolink.label, "foo@example.com");
	EXPECT_TRUE (autolink.isEmail);
}

//------------------------------------------------------------------------
TEST (markdown, invalidAutolinksFallThroughToText)
{
	for (const char* source :
		 {"<not a link>", "<>", "<https://example.com", "<foo@bar>", "<https://a b>", "<b>",
		  "<foo@@example.com>", "<@example.com>", "<foo@.example.com>", "<foo@example..com>"})
	{
		auto docPtr = parseSource (source);
		ASSERT_NE (docPtr, nullptr);
		const auto& doc = *docPtr;
		const auto& para = std::get<Paragraph> (doc.getBlocks ()[0]);
		EXPECT_EQ (textOf (para.children), source) << source;
	}
}

//------------------------------------------------------------------------
TEST (markdown, autolinkCannotSpanLines)
{
	auto docPtr = parseSource ("before <https://exa\nmple.com> after");
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;
	const auto& para = std::get<Paragraph> (doc.getBlocks ()[0]);

	for (const auto& inlineNode : para.children)
		EXPECT_FALSE (std::holds_alternative<Autolink> (inlineNode));
	EXPECT_EQ (textOf (para.children), "before <https://exa\nmple.com> after");
}

//------------------------------------------------------------------------
TEST (markdown, invalidAutolinkDoesNotPreventLaterAutolink)
{
	auto docPtr = parseSource ("< <https://example.com>");
	ASSERT_NE (docPtr, nullptr);
	const auto& doc = *docPtr;
	const auto& para = std::get<Paragraph> (doc.getBlocks ()[0]);

	ASSERT_EQ (para.children.size (), 2);
	EXPECT_EQ (std::get<Text> (para.children[0]).text, "< ");
	EXPECT_TRUE (std::holds_alternative<Autolink> (para.children[1]));
}

//------------------------------------------------------------------------
TEST (markdown, paragraphStopsBeforeBlockConstructs)
{
	struct Case
	{
		const char* source;
		bool (*isSecondBlock) (const Block&);
	};

	const Case cases[] = {
		{"text\n# Heading",
		 [] (const Block& block) { return std::holds_alternative<Heading> (block); }},
		{"text\n---",
		 [] (const Block& block) { return std::holds_alternative<ThematicBreak> (block); }},
		{"text\n> quote",
		 [] (const Block& block) { return std::holds_alternative<Blockquote> (block); }},
		{"text\n```\ncode\n```",
		 [] (const Block& block) { return std::holds_alternative<CodeBlock> (block); }},
		{"text\n- item", [] (const Block& block) { return std::holds_alternative<List> (block); }},
	};

	for (const auto& testCase : cases)
	{
		auto docPtr = parseSource (testCase.source);
		ASSERT_NE (docPtr, nullptr);
		const auto& doc = *docPtr;
		ASSERT_EQ (doc.getBlocks ().size (), 2) << testCase.source;
		EXPECT_TRUE (std::holds_alternative<Paragraph> (doc.getBlocks ()[0])) << testCase.source;
		EXPECT_TRUE (testCase.isSecondBlock (doc.getBlocks ()[1])) << testCase.source;
	}
}

//------------------------------------------------------------------------
TEST (markdown, copiedTextOutlivesDocument)
{
	Text saved;
	{
		auto doc = parseSource (std::string_view {"hello world"});
		const auto& para = std::get<Paragraph> (doc->getBlocks ()[0]);
		saved = std::get<Text> (para.children[0]);
	}

	EXPECT_EQ (saved.text, "hello world");
}

//------------------------------------------------------------------------
TEST (markdown, copiedNestedInlineOutlivesDocument)
{
	Emphasis saved;
	{
		auto doc = parseSource (std::string_view {"*one two*"});
		const auto& para = std::get<Paragraph> (doc->getBlocks ()[0]);
		saved = std::get<Emphasis> (para.children[0]);
	}

	EXPECT_EQ (textOf (saved.children), "one two");
}

//------------------------------------------------------------------------
TEST (markdown, copiedCodeSpanOutlivesDocument)
{
	CodeSpan saved;
	{
		auto doc = parseSource (std::string_view {"`a\nb`"});
		const auto& para = std::get<Paragraph> (doc->getBlocks ()[0]);
		saved = std::get<CodeSpan> (para.children[0]);
	}

	ASSERT_EQ (saved.text.size (), 2);
	EXPECT_EQ (saved.text[0], "a");
	EXPECT_EQ (saved.text[1], "b");
}

//------------------------------------------------------------------------
TEST (markdown, copiedLinkOutlivesDocument)
{
	Link saved;
	{
		auto doc = parseSource (std::string_view {"[text](url)"});
		const auto& para = std::get<Paragraph> (doc->getBlocks ()[0]);
		saved = std::get<Link> (para.children[0]);
	}

	EXPECT_EQ (saved.destination, "url");
	EXPECT_EQ (textOf (saved.children), "text");
}

//------------------------------------------------------------------------
TEST (markdown, copiedImageOutlivesDocument)
{
	Image saved;
	{
		auto doc = parseSource (std::string_view {"![alt](src)"});
		const auto& para = std::get<Paragraph> (doc->getBlocks ()[0]);
		saved = std::get<Image> (para.children[0]);
	}

	EXPECT_EQ (saved.source, "src");
	EXPECT_EQ (saved.altText, "alt");
}

//------------------------------------------------------------------------
TEST (markdown, copiedAutolinkOutlivesDocument)
{
	Autolink saved;
	{
		auto doc = parseSource (std::string_view {"<https://example.com>"});
		const auto& para = std::get<Paragraph> (doc->getBlocks ()[0]);
		saved = std::get<Autolink> (para.children[0]);
	}

	EXPECT_EQ (saved.destination, "https://example.com");
	EXPECT_EQ (saved.label, "https://example.com");
	EXPECT_FALSE (saved.isEmail);
}

//------------------------------------------------------------------------
TEST (markdown, copiedCodeBlockOutlivesDocument)
{
	CodeBlock saved;
	{
		auto doc = parseSource (std::string_view {"```cpp\nint x;\n```"});
		saved = std::get<CodeBlock> (doc->getBlocks ()[0]);
	}

	EXPECT_EQ (saved.language, "cpp");
	ASSERT_EQ (saved.text.size (), 1);
	EXPECT_EQ (saved.text[0], "int x;");
}

//------------------------------------------------------------------------
TEST (markdown, copiedTableRowOutlivesDocument)
{
	std::vector<StringView> headers;
	TableRow row;
	{
		auto doc = parseSource (std::string_view {"| a | b |\n|---|---|\n| c | d |"});
		const auto& table = std::get<Table> (doc->getBlocks ()[0]);
		headers = table.headers;
		ASSERT_EQ (table.rows.size (), 1);
		row = table.rows[0];
	}

	ASSERT_EQ (headers.size (), 2);
	EXPECT_EQ (headers[0], "a");
	EXPECT_EQ (headers[1], "b");
	ASSERT_EQ (row.size (), 2);
	EXPECT_EQ (textOf (row[0]), "c");
	EXPECT_EQ (textOf (row[1]), "d");
}

//------------------------------------------------------------------------
TEST (markdown, copiedBlockOutlivesDocument)
{
	Block saved;
	{
		auto doc = parseSource (std::string_view {"> quoted"});
		saved = doc->getBlocks ()[0];
	}

	const auto& quote = std::get<Blockquote> (saved);
	EXPECT_EQ (textOf (std::get<Paragraph> (quote.children[0]).children), "quoted");
}

//------------------------------------------------------------------------
TEST (markdown, createFromStringLiteral)
{
	auto docPtr = Markdown::Document::create ("literal text");
	ASSERT_NE (docPtr, nullptr);
	ASSERT_EQ (docPtr->getBlocks ().size (), 1);
	EXPECT_EQ (textOf (std::get<Paragraph> (docPtr->getBlocks ()[0]).children), "literal text");
}

//------------------------------------------------------------------------
TEST (markdown, orderedListStartClampsInsteadOfOverflowing)
{
	auto docPtr = parseSource (std::string_view {"99999999999999999999. item"});
	ASSERT_NE (docPtr, nullptr);
	ASSERT_EQ (docPtr->getBlocks ().size (), 1);

	const auto& list = std::get<List> (docPtr->getBlocks ()[0]);
	EXPECT_TRUE (list.ordered);
	EXPECT_EQ (list.start, std::numeric_limits<int32_t>::max ());
	ASSERT_EQ (list.items.size (), 1);
	EXPECT_EQ (textOf (std::get<Paragraph> (list.items[0].children[0]).children), "item");
}

//------------------------------------------------------------------------
TEST (markdown, stringViewComparesToItself)
{
	Text first;
	Text second;
	{
		auto doc = parseSource (std::string_view {"same"});
		first = std::get<Text> (std::get<Paragraph> (doc->getBlocks ()[0]).children[0]);
	}
	{
		auto doc = parseSource (std::string_view {"same"});
		second = std::get<Text> (std::get<Paragraph> (doc->getBlocks ()[0]).children[0]);
	}

	EXPECT_EQ (first.text, second.text);
	EXPECT_NE (first.text, StringView {});
}

//------------------------------------------------------------------------
} // Markdown
