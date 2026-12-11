#include "mdparser/mdparser.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <limits>
#include <list>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

//------------------------------------------------------------------------
namespace Markdown {

//------------------------------------------------------------------------
namespace {

//------------------------------------------------------------------------
// Helper functions
bool isWhitespace (char c) { return c == ' ' || c == '\t'; }

std::string_view trim (std::string_view str)
{
	auto start = str.find_first_not_of (" \t\n\r");
	if (start == std::string_view::npos)
		return {};
	auto end = str.find_last_not_of (" \t\n\r");
	return str.substr (start, end - start + 1);
}

//------------------------------------------------------------------------
// Remove leading whitespace but keep the line ending as written, so hard-break markers can be
// detected while parsing inline content.
std::string_view trimStart (std::string_view str)
{
	auto start = str.find_first_not_of (" \t\n\r");
	if (start == std::string_view::npos)
		return {};
	return str.substr (start);
}

//------------------------------------------------------------------------
bool isBlank (std::string_view line) { return trim (line).empty (); }

// Number of leading whitespace characters, used as an indentation column.
std::size_t leadingIndent (std::string_view line)
{
	std::size_t indent = 0;
	while (indent < line.size () && isWhitespace (line[indent]))
		++indent;
	return indent;
}

// Remove up to `columns` leading whitespace characters.
std::string_view stripIndent (std::string_view line, std::size_t columns)
{
	std::size_t removed = 0;
	while (removed < line.size () && removed < columns && isWhitespace (line[removed]))
		++removed;
	return line.substr (removed);
}

bool isQuoteLine (std::string_view line)
{
	auto trimmed = trim (line);
	return !trimmed.empty () && trimmed[0] == '>';
}

//------------------------------------------------------------------------
// Limits that keep pathological input from exhausting the stack.
constexpr std::size_t maxInlineNesting = 64;
constexpr std::size_t maxBlockNesting = 64;

//------------------------------------------------------------------------
// Markdown syntax limits.
constexpr std::size_t minThematicBreakLength = 3;
constexpr std::size_t minFenceLength = 3;
constexpr std::size_t taskMarkerLength = 3;
constexpr int32_t maxHeadingLevel = 6;
constexpr std::size_t minUriSchemeLength = 2;
constexpr std::size_t maxUriSchemeLength = 32;

//------------------------------------------------------------------------
// Delimiters whose positions are indexed so repeated closer searches stay
// logarithmic instead of rescanning the remaining input for every opener.
constexpr std::size_t indexedCharCount = 8;

std::size_t indexSlot (char c)
{
	switch (c)
	{
		case '<':
			return 0;
		case '>':
			return 1;
		case ']':
			return 2;
		case ')':
			return 3;
		case '*':
			return 4;
		case '_':
			return 5;
		case '~':
			return 6;
		case '`':
			return 7;
		default:
			return indexedCharCount;
	}
}

std::vector<std::string_view> splitLines (std::string_view source)
{
	std::vector<std::string_view> lines;

	std::size_t start = 0;
	while (start < source.size ())
	{
		std::size_t end = source.find ('\n', start);
		if (end == std::string_view::npos)
			end = source.size ();

		auto line = source.substr (start, end - start);
		if (!line.empty () && line.back () == '\r')
			line.remove_suffix (1);
		lines.emplace_back (line);

		if (end == source.size ())
			break;
		start = end + 1;
	}

	return lines;
}

//------------------------------------------------------------------------
// Attaches shared ownership of the source buffer to a set of raw views.
std::vector<StringView> ownAll (const std::shared_ptr<const std::string>& owner,
								const std::vector<std::string_view>& views)
{
	std::vector<StringView> result;
	result.reserve (views.size ());
	for (auto view : views)
		result.emplace_back (owner, view);
	return result;
}

//------------------------------------------------------------------------
// Presents several source-line views as one logical inline text. Line
// boundaries are virtual '\n' characters between the line views.
class InlineText
{
public:
	explicit InlineText (const std::vector<std::string_view>& lines) : lines (lines)
	{
		starts.reserve (lines.size ());
		std::size_t offset = 0;
		for (std::size_t i = 0; i < lines.size (); ++i)
		{
			starts.emplace_back (offset);
			offset += lines[i].size ();
			if (i + 1 < lines.size ())
				++offset;
		}
		totalSize = offset;

		// Index delimiters once so repeated closer searches are logarithmic.
		for (std::size_t i = 0; i < lines.size (); ++i)
		{
			const auto line = lines[i];
			for (std::size_t j = 0; j < line.size (); ++j)
			{
				auto slot = indexSlot (line[j]);
				if (slot < positions.size ())
					positions[slot].emplace_back (starts[i] + j);
			}
		}
	}

	std::size_t size () const { return totalSize; }

	char operator[] (std::size_t pos) const
	{
		auto line = lineIndex (pos);
		auto localPos = pos - starts[line];
		if (localPos < lines[line].size ())
			return lines[line][localPos];
		return '\n';
	}

	std::size_t find (char c, std::size_t start) const
	{
		auto slot = indexSlot (c);
		if (slot < positions.size ())
		{
			const auto& occurrences = positions[slot];
			auto it = std::lower_bound (occurrences.begin (), occurrences.end (), start);
			return it == occurrences.end () ? std::string_view::npos
											: static_cast<std::size_t> (*it);
		}

		return findLinear (c, start);
	}

	bool sameLine (std::size_t start, std::size_t end) const
	{
		return lineIndex (start) == lineIndex (end);
	}

	// True when `pos` is the end of a source line or the end of the whole text.
	bool isLineEnd (std::size_t pos) const
	{
		return pos >= totalSize || (*this)[pos] == '\n';
	}

	std::string_view lineSlice (std::size_t start, std::size_t end) const
	{
		auto line = lineIndex (start);
		auto localStart = start - starts[line];
		auto localEnd = end - starts[line];
		return lines[line].substr (localStart, localEnd - localStart);
	}

	template<typename Callback>
	void forEachFragment (std::size_t start, std::size_t end, Callback&& callback) const
	{
		if (start >= end || lines.empty ())
			return;

		auto startLine = lineIndex (start);
		auto endLine = lineIndex (end);
		for (auto line = startLine; line <= endLine; ++line)
		{
			auto localStart = line == startLine ? start - starts[line] : 0;
			auto localEnd = line == endLine ? end - starts[line] : lines[line].size ();
			if (localStart > lines[line].size ())
				localStart = lines[line].size ();
			if (localEnd > lines[line].size ())
				localEnd = lines[line].size ();
			if (localEnd < localStart)
				localEnd = localStart;
			const bool followedByBreak = line < endLine;
			callback (lines[line].substr (localStart, localEnd - localStart), followedByBreak);
		}
	}

	std::vector<std::string_view> fragments (std::size_t start, std::size_t end) const
	{
		std::vector<std::string_view> result;
		forEachFragment (start, end,
						 [&] (std::string_view fragment, bool) { result.emplace_back (fragment); });
		return result;
	}

private:
	std::size_t findLinear (char c, std::size_t start) const
	{
		if (start >= totalSize)
			return std::string_view::npos;

		auto line = lineIndex (start);
		auto localStart = start - starts[line];

		while (line < lines.size ())
		{
			if (localStart < lines[line].size ())
			{
				auto found = lines[line].find (c, localStart);
				if (found != std::string_view::npos)
					return starts[line] + found;
			}
			else if (c == '\n')
			{
				return start;
			}

			if (line + 1 >= lines.size ())
				break;

			auto newlinePos = starts[line] + lines[line].size ();
			if (c == '\n' && newlinePos >= start)
				return newlinePos;

			++line;
			localStart = 0;
		}

		return std::string_view::npos;
	}

	std::size_t lineIndex (std::size_t pos) const
	{
		auto it = std::upper_bound (starts.begin (), starts.end (), pos);
		return static_cast<std::size_t> (it - starts.begin () - 1);
	}

	const std::vector<std::string_view>& lines;
	std::vector<std::size_t> starts;
	std::array<std::vector<std::size_t>, indexedCharCount> positions;
	std::size_t totalSize = 0;
};

//------------------------------------------------------------------------
struct LineEnding
{
	std::string_view text;
	bool isHard = false;
};

// Strip trailing whitespace and recognize the hard-break markers that precede a source line
// ending. A fragment that ends in the middle of a line is left untouched.
LineEnding splitLineEnding (std::string_view fragment, bool followedByBreak, bool atLineEnd)
{
	if (!atLineEnd)
		return {fragment, false};

	// Two or more trailing spaces are a hard break.
	std::size_t trailingSpaces = 0;
	while (trailingSpaces < fragment.size () &&
		   fragment[fragment.size () - 1 - trailingSpaces] == ' ')
	{
		++trailingSpaces;
	}

	bool isHard = followedByBreak && trailingSpaces >= 2;

	auto text = fragment;
	while (!text.empty () && (text.back () == ' ' || text.back () == '\t'))
		text.remove_suffix (1);

	// A single trailing backslash is a hard break. An even run of backslashes is a literal
	// backslash followed by an escaped one.
	if (followedByBreak && !isHard && !text.empty () && text.back () == '\\')
	{
		std::size_t backslashes = 0;
		while (backslashes < text.size () &&
			   text[text.size () - 1 - backslashes] == '\\')
		{
			++backslashes;
		}
		if (backslashes % 2 == 1)
		{
			text.remove_suffix (1);
			isHard = true;
		}
	}

	return {text, isHard};
}

//------------------------------------------------------------------------
void appendText (std::vector<Inline>& result, const InlineText& text, std::size_t start,
				 std::size_t end, const std::shared_ptr<const std::string>& owner)
{
	const bool rangeEndsAtLineEnd = text.isLineEnd (end);
	text.forEachFragment (start, end, [&] (std::string_view fragment, bool followedByBreak) {
		auto ending = splitLineEnding (fragment, followedByBreak,
									   followedByBreak || rangeEndsAtLineEnd);
		if (!ending.text.empty ())
			result.emplace_back (Text {StringView {owner, ending.text}});
		if (followedByBreak)
		{
			if (ending.isHard)
				result.emplace_back (HardBreak {});
			else
				result.emplace_back (SoftBreak {});
		}
	});
}

//------------------------------------------------------------------------
// Check if a line is a thematic break (horizontal rule)
bool isThematicBreak (std::string_view line)
{
	auto trimmed = trim (line);
	if (trimmed.size () < minThematicBreakLength)
		return false;

	char marker = trimmed[0];
	if (marker != '*' && marker != '-' && marker != '_')
		return false;

	for (std::size_t i = 1; i < trimmed.size (); ++i)
	{
		if (trimmed[i] != marker && !isWhitespace (trimmed[i]))
			return false;
	}

	// Count actual marker characters
	std::size_t count = 0;
	for (char c : trimmed)
	{
		if (c == marker)
			++count;
	}
	return count >= minThematicBreakLength;
}

//------------------------------------------------------------------------
// Check if a line is a heading, returns level if so
std::optional<int32_t> isHeading (std::string_view line)
{
	auto trimmed = trim (line);
	if (trimmed.empty () || trimmed[0] != '#')
		return std::nullopt;

	int32_t level = 0;
	for (char c : trimmed)
	{
		if (c == '#')
			++level;
		else
			break;
	}

	if (level > maxHeadingLevel)
		return std::nullopt;

	// Must be followed by space or end
	if (static_cast<std::size_t> (level) >= trimmed.size ())
		return std::nullopt;
	if (!isWhitespace (trimmed[static_cast<std::size_t> (level)]))
		return std::nullopt;

	return level;
}

//------------------------------------------------------------------------
// Check if a line starts a list item.
// Returns the position after the list marker, or nullopt if not a list item.
std::optional<std::size_t> findListMarker (std::string_view line)
{
	auto trimmed = trim (line);
	if (trimmed.empty ())
		return std::nullopt;

	// Unordered: -, +, * followed by space
	if ((trimmed[0] == '-' || trimmed[0] == '+' || trimmed[0] == '*') && trimmed.size () > 1 &&
		isWhitespace (trimmed[1]))
	{
		return 2;
	}

	// Ordered: digits followed by . or ) and space
	std::size_t pos = 0;
	while (pos < trimmed.size () && std::isdigit (static_cast<unsigned char> (trimmed[pos])))
		++pos;

	if (pos > 0 && pos < trimmed.size () && (trimmed[pos] == '.' || trimmed[pos] == ')') &&
		pos + 1 < trimmed.size () && isWhitespace (trimmed[pos + 1]))
	{
		return pos + 2;
	}

	return std::nullopt;
}

//------------------------------------------------------------------------
// True when a line starts a block-level construct, and therefore cannot be a
// lazy paragraph continuation.
bool startsBlock (std::string_view line)
{
	auto trimmed = trim (line);
	if (trimmed.empty ())
		return false;

	if (isHeading (line).has_value () || isThematicBreak (line) || isQuoteLine (line))
		return true;

	if ((trimmed[0] == '`' || trimmed[0] == '~') && trimmed.size () >= minFenceLength &&
		trimmed[1] == trimmed[0] && trimmed[2] == trimmed[0])
		return true;

	return findListMarker (line).has_value ();
}

//------------------------------------------------------------------------
std::size_t findWithin (const InlineText& text, char c, std::size_t start, std::size_t end)
{
	auto found = text.find (c, start);
	return found < end ? found : std::string_view::npos;
}

//------------------------------------------------------------------------
bool hasInvalidAutolinkChar (std::string_view text)
{
	for (char c : text)
	{
		if (isWhitespace (c) || c == '<' || c == '>')
			return true;
	}
	return false;
}

//------------------------------------------------------------------------
// URI autolink: a letter-led scheme of 2 to 32 characters, ':', then a non-empty body.
bool isAutolinkUri (std::string_view content)
{
	auto colon = content.find (':');
	if (colon == std::string_view::npos)
		return false;

	auto scheme = content.substr (0, colon);
	if (scheme.size () < minUriSchemeLength || scheme.size () > maxUriSchemeLength)
		return false;
	if (!std::isalpha (static_cast<unsigned char> (scheme[0])))
		return false;
	for (char c : scheme.substr (1))
	{
		if (!std::isalnum (static_cast<unsigned char> (c)) && c != '+' && c != '-' && c != '.')
			return false;
	}

	auto body = content.substr (colon + 1);
	return !body.empty () && !hasInvalidAutolinkChar (body);
}

//------------------------------------------------------------------------
// Email autolink: local part, '@', and a dotted domain with non-empty labels.
bool isAutolinkEmail (std::string_view content)
{
	if (content.empty () || hasInvalidAutolinkChar (content))
		return false;

	auto at = content.find ('@');
	if (at == std::string_view::npos || at == 0 || at + 1 >= content.size ())
		return false;
	if (content.find ('@', at + 1) != std::string_view::npos)
		return false;

	auto domain = content.substr (at + 1);
	if (domain.find ('.') == std::string_view::npos)
		return false;
	if (domain.front () == '.' || domain.back () == '.')
		return false;
	return domain.find ("..") == std::string_view::npos;
}

//------------------------------------------------------------------------
struct InlineToken
{
	Inline node;
	std::string_view run;
	std::shared_ptr<const std::string> owner;
	std::size_t count = 0;
	std::size_t depth = 0;
	char marker = 0;
	bool isDelimiter = false;
	bool canOpen = false;
	bool canClose = false;
};

InlineToken makeNodeToken (Inline node, std::size_t depth = 0)
{
	InlineToken token;
	token.node = std::move (node);
	token.depth = depth;
	return token;
}

InlineToken makeDelimiterToken (char marker, std::string_view run,
								std::shared_ptr<const std::string> owner, bool canOpen,
								bool canClose)
{
	InlineToken token;
	token.isDelimiter = true;
	token.marker = marker;
	token.run = run;
	token.owner = std::move (owner);
	token.count = run.size ();
	token.canOpen = canOpen;
	token.canClose = canClose;
	return token;
}

bool isFlankingWhitespace (char c) { return std::isspace (static_cast<unsigned char> (c)) != 0; }

bool isFlankingPunctuation (char c) { return std::ispunct (static_cast<unsigned char> (c)) != 0; }

//------------------------------------------------------------------------
void appendTextTokens (std::list<InlineToken>& tokens, const InlineText& text, std::size_t start,
					   std::size_t end, const std::shared_ptr<const std::string>& owner)
{
	const bool rangeEndsAtLineEnd = text.isLineEnd (end);
	text.forEachFragment (start, end, [&] (std::string_view fragment, bool followedByBreak) {
		auto ending = splitLineEnding (fragment, followedByBreak,
									   followedByBreak || rangeEndsAtLineEnd);
		if (!ending.text.empty ())
			tokens.emplace_back (makeNodeToken (Text {StringView {owner, ending.text}}));
		if (followedByBreak)
		{
			if (ending.isHard)
				tokens.emplace_back (makeNodeToken (HardBreak {}));
			else
				tokens.emplace_back (makeNodeToken (SoftBreak {}));
		}
	});
}

//------------------------------------------------------------------------
using TokenIterator = std::list<InlineToken>::iterator;

bool exceedsDepth (TokenIterator opener, TokenIterator closer)
{
	std::size_t depth = 0;
	for (auto it = std::next (opener); it != closer; ++it)
		depth = std::max (depth, it->depth);
	return depth + 1 > maxInlineNesting;
}

std::optional<std::size_t> findOpener (const std::vector<TokenIterator>& openers,
									   TokenIterator closer)
{
	for (std::size_t n = openers.size (); n > 0; --n)
	{
		auto opener = openers[n - 1];
		if (opener->marker != closer->marker || opener->count == 0)
			continue;

		if (closer->marker == '~')
		{
			if (opener->count < 2 || closer->count < 2)
				continue;
		}
		else
		{
			// CommonMark rule of 3: both-sided delimiters cannot match when the sum of
			// their run lengths is a multiple of three, unless both are.
			const bool oddMatch = (opener->canClose || closer->canOpen) &&
								  (opener->count + closer->count) % 3 == 0 &&
								  (opener->count % 3 != 0 || closer->count % 3 != 0);
			if (oddMatch)
				continue;
		}

		if (exceedsDepth (opener, closer))
			continue;

		return n - 1;
	}
	return std::nullopt;
}

//------------------------------------------------------------------------
struct Children
{
	std::vector<Inline> nodes;
	std::size_t depth = 0;
};

Children collectChildren (TokenIterator opener, TokenIterator closer,
						  std::list<InlineToken>& tokens)
{
	Children children;
	auto it = std::next (opener);
	while (it != closer)
	{
		children.depth = std::max (children.depth, it->depth);
		if (it->isDelimiter)
		{
			if (it->count > 0)
			{
				children.nodes.emplace_back (
					Text {StringView {it->owner, it->run.substr (0, it->count)}});
			}
		}
		else
		{
			children.nodes.emplace_back (std::move (it->node));
		}
		it = tokens.erase (it);
	}
	return children;
}

void processEmphasis (std::list<InlineToken>& tokens)
{
	std::vector<TokenIterator> openers;
	auto it = tokens.begin ();
	while (it != tokens.end ())
	{
		if (!it->isDelimiter)
		{
			++it;
			continue;
		}

		bool erased = false;
		while (it->canClose && it->count > 0)
		{
			auto openerIndex = findOpener (openers, it);
			if (!openerIndex)
				break;

			auto opener = openers[*openerIndex];
			openers.resize (*openerIndex);

			const bool useTwo = opener->count >= 2 && it->count >= 2;
			if (it->marker == '~' && !useTwo)
				break;
			const std::size_t use = useTwo ? 2 : 1;

			Children children = collectChildren (opener, it, tokens);
			const std::size_t nodeDepth = children.depth + 1;

			Inline node;
			if (it->marker == '~')
				node = Strikethrough {std::move (children.nodes)};
			else if (useTwo)
				node = StrongEmphasis {std::move (children.nodes)};
			else
				node = Emphasis {std::move (children.nodes)};

			tokens.insert (it, makeNodeToken (std::move (node), nodeDepth));

			opener->count -= use;
			it->count -= use;

			if (opener->count == 0)
			{
				tokens.erase (opener);
			}
			else if (it->marker != '~' || opener->count >= 2)
			{
				openers.push_back (opener);
			}

			if (it->count == 0)
			{
				auto next = std::next (it);
				tokens.erase (it);
				it = next;
				erased = true;
				break;
			}
		}

		if (erased)
			continue;

		if (it->canOpen && it->count > 0 && (it->marker != '~' || it->count >= 2))
			openers.push_back (it);
		++it;
	}
}

//------------------------------------------------------------------------
std::vector<Inline> resolveEmphasis (std::list<InlineToken>& tokens)
{
	processEmphasis (tokens);

	std::vector<Inline> result;
	for (auto& token : tokens)
	{
		if (token.isDelimiter)
		{
			if (token.count > 0)
			{
				result.emplace_back (
					Text {StringView {token.owner, token.run.substr (0, token.count)}});
			}
		}
		else
		{
			result.emplace_back (std::move (token.node));
		}
	}
	return result;
}

//------------------------------------------------------------------------
// Parse inline text into vector<Inline>
std::vector<Inline> parseInlineRange (const InlineText& text, std::size_t start, std::size_t end,
									  const std::shared_ptr<const std::string>& owner,
									  std::size_t depth = 0)
{
	// Beyond the nesting limit, keep the remaining content as literal text.
	if (depth >= maxInlineNesting)
	{
		std::vector<Inline> result;
		appendText (result, text, start, end, owner);
		return result;
	}

	std::list<InlineToken> tokens;
	std::size_t pos = start;
	std::size_t textStart = start;

	auto flushText = [&] (std::size_t flushEnd) {
		appendTextTokens (tokens, text, textStart, flushEnd, owner);
		textStart = flushEnd;
	};

	while (pos < end)
	{
		// Code spans (backticks)
		if (text[pos] == '`')
		{
			auto ticksStart = pos;
			std::size_t ticks = 0;
			while (pos < end && text[pos] == '`')
			{
				++pos;
				++ticks;
			}

			auto contentStart = pos;
			auto closePos = contentStart;
			bool found = false;
			while (true)
			{
				closePos = findWithin (text, '`', closePos, end);
				if (closePos == std::string_view::npos)
					break;

				std::size_t count = 0;
				auto tmp = closePos;
				while (tmp < end && text[tmp] == '`')
				{
					++tmp;
					++count;
				}
				if (count == ticks)
				{
					found = true;
					break;
				}
				closePos = tmp;
			}

			if (!found)
			{
				flushText (ticksStart);
				continue;
			}

			flushText (ticksStart);
			tokens.emplace_back (makeNodeToken (
				CodeSpan {ownAll (owner, text.fragments (contentStart, closePos))}));
			pos = closePos + ticks;
			textStart = pos;
			continue;
		}

		// Emphasis delimiter runs
		if (text[pos] == '*' || text[pos] == '_' || text[pos] == '~')
		{
			const auto runStart = pos;
			const char marker = text[pos];
			while (pos < end && text[pos] == marker)
				++pos;

			flushText (runStart);

			const bool atStart = runStart == start;
			const bool atEnd = pos == end;
			const char before = atStart ? '\n' : text[runStart - 1];
			const char after = atEnd ? '\n' : text[pos];

			const bool beforeWhitespace = atStart || isFlankingWhitespace (before);
			const bool afterWhitespace = atEnd || isFlankingWhitespace (after);
			const bool beforePunctuation = !atStart && isFlankingPunctuation (before);
			const bool afterPunctuation = !atEnd && isFlankingPunctuation (after);

			const bool leftFlanking =
				!afterWhitespace && (!afterPunctuation || beforeWhitespace || beforePunctuation);
			const bool rightFlanking =
				!beforeWhitespace && (!beforePunctuation || afterWhitespace || afterPunctuation);

			bool canOpen = leftFlanking;
			bool canClose = rightFlanking;
			if (marker == '_')
			{
				canOpen = leftFlanking && (!rightFlanking || beforePunctuation);
				canClose = rightFlanking && (!leftFlanking || afterPunctuation);
			}

			tokens.emplace_back (makeDelimiterToken (
				marker, text.lineSlice (runStart, pos), owner, canOpen, canClose));
			textStart = pos;
			continue;
		}

		// Autolinks <destination>
		if (text[pos] == '<')
		{
			auto close = findWithin (text, '>', pos + 1, end);
			auto nestedOpen = findWithin (text, '<', pos + 1, end);

			// Nested '<' means the content is invalid; skip the expensive check.
			if (close != std::string_view::npos &&
				(nestedOpen == std::string_view::npos || nestedOpen > close) &&
				text.sameLine (pos, close))
			{
				auto content = text.lineSlice (pos + 1, close);
				bool isEmail = false;
				bool valid = isAutolinkUri (content);
				if (!valid)
				{
					isEmail = isAutolinkEmail (content);
					valid = isEmail;
				}

				if (valid)
				{
					flushText (pos);
					tokens.emplace_back (makeNodeToken (Autolink {StringView {owner, content},
																  StringView {owner, content},
																  isEmail}));
					pos = close + 1;
					textStart = pos;
					continue;
				}
			}
			// Not a valid autolink
			++pos;
			continue;
		}

		// Links [text](url)
		if (text[pos] == '[')
		{
			auto linkTextStart = pos + 1;
			auto closeBracket = findWithin (text, ']', linkTextStart, end);
			if (closeBracket != std::string_view::npos && closeBracket + 1 < end &&
				text[closeBracket + 1] == '(')
			{
				auto urlStart = closeBracket + 2;
				auto closeParen = findWithin (text, ')', urlStart, end);
				if (closeParen != std::string_view::npos && text.sameLine (urlStart, closeParen))
				{
					auto linkText =
						parseInlineRange (text, linkTextStart, closeBracket, owner, depth + 1);
					auto url = text.lineSlice (urlStart, closeParen);
					flushText (pos);
					tokens.emplace_back (
						makeNodeToken (Link {StringView {owner, url}, std::move (linkText)}));
					pos = closeParen + 1;
					textStart = pos;
					continue;
				}
			}
			// Not a valid link
			++pos;
			continue;
		}

		// Images ![alt](url)
		if (text[pos] == '!' && pos + 1 < end && text[pos + 1] == '[')
		{
			auto altStart = pos + 2;
			auto closeBracket = findWithin (text, ']', altStart, end);
			if (closeBracket != std::string_view::npos && closeBracket + 1 < end &&
				text[closeBracket + 1] == '(')
			{
				auto urlStart = closeBracket + 2;
				auto closeParen = findWithin (text, ')', urlStart, end);
				if (closeParen != std::string_view::npos &&
					text.sameLine (altStart, closeBracket) && text.sameLine (urlStart, closeParen))
				{
					auto alt = text.lineSlice (altStart, closeBracket);
					auto url = text.lineSlice (urlStart, closeParen);
					flushText (pos);
					tokens.emplace_back (makeNodeToken (
						Image {StringView {owner, url}, StringView {owner, alt}}));
					pos = closeParen + 1;
					textStart = pos;
					continue;
				}
			}
			// Not a valid image
			++pos;
			continue;
		}

		// Regular text
		++pos;
	}

	flushText (end);
	return resolveEmphasis (tokens);
}

//------------------------------------------------------------------------
std::vector<Inline> parseInline (const std::vector<std::string_view>& lines,
								 const std::shared_ptr<const std::string>& owner)
{
	InlineText text (lines);
	return parseInlineRange (text, 0, text.size (), owner);
}

//------------------------------------------------------------------------
std::vector<Inline> parseInline (std::string_view line,
								 const std::shared_ptr<const std::string>& owner)
{
	std::vector<std::string_view> lines {line};
	return parseInline (lines, owner);
}

//------------------------------------------------------------------------
// Check if a line is a table row (contains |)
bool isTableRow (std::string_view line) { return line.find ('|') != std::string_view::npos; }

//------------------------------------------------------------------------
// Check if a line is a table separator (e.g., ---|---)
bool isTableSeparator (std::string_view line)
{
	auto trimmed = trim (line);
	if (trimmed.find ('|') == std::string_view::npos &&
		trimmed.find ('-') == std::string_view::npos)
		return false;

	// Replace dashes and pipes with spaces, check if only spaces remain
	for (char c : trimmed)
	{
		if (c != '-' && c != '|' && c != ':' && !isWhitespace (c))
			return false;
	}

	// Must have at least one dash
	for (char c : trimmed)
	{
		if (c == '-')
			return true;
	}
	return false;
}

//------------------------------------------------------------------------
// Split a table row into cells
std::vector<std::string_view> splitTableRow (std::string_view line)
{
	auto trimmed = trim (line);
	// Remove leading and trailing pipes
	if (!trimmed.empty () && trimmed.front () == '|')
		trimmed.remove_prefix (1);
	if (!trimmed.empty () && trimmed.back () == '|')
		trimmed.remove_suffix (1);

	std::vector<std::string_view> cells;
	if (trimmed.empty ())
		return cells;

	std::size_t start = 0;
	while (true)
	{
		std::size_t end = trimmed.find ('|', start);
		if (end == std::string_view::npos)
		{
			cells.emplace_back (trim (trimmed.substr (start)));
			break;
		}
		cells.emplace_back (trim (trimmed.substr (start, end - start)));
		start = end + 1;
	}
	return cells;
}

//------------------------------------------------------------------------
// Parse table starting at line index i, returns number of lines consumed
std::optional<std::size_t> parseTable (const std::vector<std::string_view>& lines, std::size_t i,
									   std::vector<Block>& blocks,
									   const std::shared_ptr<const std::string>& owner)
{
	// Line i is header, line i+1 is separator, line i+2+ are rows
	std::size_t j = i + 2;

	Table table;

	// Parse header
	std::vector<std::string_view> headerCells = splitTableRow (lines[i]);
	for (auto cell : headerCells)
	{
		table.headers.emplace_back (owner, cell);
	}

	// Parse rows
	while (j < lines.size () && isTableRow (lines[j]) && !isTableSeparator (lines[j]) &&
		   !lines[j].empty ())
	{
		std::vector<std::string_view> cells = splitTableRow (lines[j]);
		TableRow row;
		for (auto cell : cells)
			row.emplace_back (parseInline (cell, owner));
		table.rows.emplace_back (std::move (row));
		++j;
	}

	blocks.emplace_back (std::move (table));
	return j - i;
}

//------------------------------------------------------------------------
void parseBlocks (const std::vector<std::string_view>& lines, std::vector<Block>& blocks,
				  const std::shared_ptr<const std::string>& owner, std::size_t depth = 0);

//------------------------------------------------------------------------
// Parse blockquote lines
std::vector<Block> parseBlockquote (const std::vector<std::string_view>& lines, std::size_t start,
									std::size_t end,
									const std::shared_ptr<const std::string>& owner,
									std::size_t depth)
{
	// Collect blockquote content
	std::vector<std::string_view> content;
	for (std::size_t i = start; i < end; ++i)
	{
		auto line = lines[i];
		auto trimmed = trim (line);
		if (!trimmed.empty () && trimmed[0] == '>')
		{
			auto inner = trimStart (line);
			inner.remove_prefix (1);
			// Remove one leading space if present
			if (!inner.empty () && inner[0] == ' ')
				inner.remove_prefix (1);
			content.emplace_back (inner);
		}
		else if (trimmed.empty ())
		{
			content.emplace_back (std::string_view {});
		}
		else
		{
			// Lazy continuation: the line belongs to the quote's paragraph even
			// though it does not carry a '>' marker.
			content.emplace_back (trimStart (line));
		}
	}

	// Parse the content as blocks
	std::vector<Block> blocks;
	parseBlocks (content, blocks, owner, depth + 1);
	return blocks;
}

//------------------------------------------------------------------------
// Parse list starting at line index i
std::optional<std::size_t> parseList (const std::vector<std::string_view>& lines, std::size_t i,
									  std::vector<Block>& blocks,
									  const std::shared_ptr<const std::string>& owner,
									  std::size_t depth)
{
	if (!findListMarker (lines[i]).has_value ())
		return std::nullopt;

	// Determine if ordered or unordered
	auto firstTrimmed = trim (lines[i]);
	bool ordered = false;
	if (!firstTrimmed.empty ())
	{
		// Check if starts with digit
		if (std::isdigit (static_cast<unsigned char> (firstTrimmed[0])))
			ordered = true;
	}

	List list;
	list.ordered = ordered;

	// Get start number for ordered lists
	if (ordered)
	{
		int32_t start = 0;
		const auto parsed = std::from_chars (firstTrimmed.data (),
											 firstTrimmed.data () + firstTrimmed.size (), start);
		if (parsed.ec == std::errc::result_out_of_range)
			start = std::numeric_limits<int32_t>::max ();
		else if (parsed.ec != std::errc {})
			start = 1;
		list.start = start;
	}
	else
	{
		list.start = 1;
	}

	std::size_t j = i;
	while (j < lines.size ())
	{
		if (!findListMarker (lines[j]).has_value ())
			break;

		const auto raw = lines[j];
		const std::size_t markerIndent = leadingIndent (raw);
		const auto trimmed = trim (raw);

		std::size_t contentStart = 0;
		if (!ordered)
		{
			// Skip marker and one following space.
			if (trimmed.size () >= 2)
				contentStart = 2;
		}
		else
		{
			// Skip digits and . or )
			while (contentStart < trimmed.size () &&
				   (std::isdigit (static_cast<unsigned char> (trimmed[contentStart])) ||
					trimmed[contentStart] == '.' || trimmed[contentStart] == ')'))
			{
				++contentStart;
			}
			// Skip space
			if (contentStart < trimmed.size () && isWhitespace (trimmed[contentStart]))
				++contentStart;
		}

		const std::size_t contentIndent = markerIndent + contentStart;
		auto content = raw.substr (markerIndent + contentStart);

		ListItem item;
		item.isTask = false;
		item.checked = false;

		// Check for task list item: exactly "[ ]", "[x]" or "[X]" followed by content.
		if (content.size () >= taskMarkerLength && content[0] == '[' &&
			(content[1] == ' ' || content[1] == 'x' || content[1] == 'X') && content[2] == ']')
		{
			item.isTask = true;
			item.checked = (content[1] == 'x' || content[1] == 'X');
			content = trimStart (content.substr (3));
		}

		// Collect the item's own line and any indented continuation lines. A line that
		// is indented to the item's content column belongs to this item; less indented
		// lines end it.
		std::vector<std::string_view> itemLines;
		itemLines.emplace_back (content);

		std::size_t next = j + 1;
		while (next < lines.size ())
		{
			auto continuation = lines[next];
			if (isBlank (continuation))
			{
				// Keep blank lines only when the item content resumes after them.
				std::size_t lookahead = next;
				while (lookahead < lines.size () && isBlank (lines[lookahead]))
					++lookahead;

				if (lookahead < lines.size () &&
					leadingIndent (lines[lookahead]) >= contentIndent)
				{
					while (next < lookahead)
					{
						itemLines.emplace_back (std::string_view {});
						++next;
					}
					continue;
				}
				break;
			}

			const std::size_t continuationIndent = leadingIndent (continuation);

			// A marker at or before this item's marker starts a sibling item.
			if (findListMarker (continuation).has_value () && continuationIndent <= markerIndent)
				break;

			// Lines that are not indented into the item are not continuations.
			if (continuationIndent < contentIndent)
				break;

			itemLines.emplace_back (stripIndent (continuation, contentIndent));
			++next;
		}

		parseBlocks (itemLines, item.children, owner, depth + 1);
		list.items.emplace_back (std::move (item));
		j = next;
	}

	blocks.emplace_back (std::move (list));
	return j - i;
}

//------------------------------------------------------------------------
// Parse code block (fenced with ``` or ~~~)
std::optional<std::size_t> parseCodeBlock (const std::vector<std::string_view>& lines,
										   std::size_t i, std::vector<Block>& blocks,
										   const std::shared_ptr<const std::string>& owner)
{
	auto trimmed = trim (lines[i]);
	if (trimmed.size () < minFenceLength)
		return std::nullopt;

	char fence = trimmed[0];
	if (fence != '`' && fence != '~')
		return std::nullopt;

	// Count fence length
	std::size_t fenceLen = 0;
	while (fenceLen < trimmed.size () && trimmed[fenceLen] == fence)
		++fenceLen;

	if (fenceLen < minFenceLength)
		return std::nullopt;

	// Language after fence
	auto language = trim (trimmed.substr (fenceLen));

	// Collect code content
	std::vector<StringView> codeLines;
	std::size_t j = i + 1;
	while (j < lines.size ())
	{
		auto line = lines[j];
		auto lineTrimmed = trim (line);
		if (lineTrimmed.size () >= fenceLen && lineTrimmed.find_first_not_of (fence) >= fenceLen)
		{
			// Closing fence
			++j;
			break;
		}
		codeLines.emplace_back (owner, line);
		++j;
	}

	CodeBlock block;
	block.language = StringView {owner, language};
	block.text = std::move (codeLines);
	blocks.emplace_back (std::move (block));
	return j - i;
}

//------------------------------------------------------------------------
void parseBlocks (const std::vector<std::string_view>& lines, std::vector<Block>& blocks,
				  const std::shared_ptr<const std::string>& owner, std::size_t depth)
{
	if (lines.empty ())
		return;

	// Keep pathological nesting from exhausting the stack: flatten the rest.
	if (depth >= maxBlockNesting)
	{
		Paragraph para;
		std::vector<std::string_view> paraLines;
		for (auto line : lines)
		{
			if (!isBlank (line))
				paraLines.emplace_back (trimStart (line));
		}
		para.children = parseInline (paraLines, owner);
		if (!para.children.empty ())
			blocks.emplace_back (std::move (para));
		return;
	}

	// Parse blocks
	std::size_t i = 0;
	while (i < lines.size ())
	{
		auto trimmed = trim (lines[i]);

		// Skip blank lines
		if (trimmed.empty ())
		{
			++i;
			continue;
		}

		// Check for code block
		if (auto consumed = parseCodeBlock (lines, i, blocks, owner))
		{
			i += *consumed;
			continue;
		}

		// Check for heading
		if (auto level = isHeading (lines[i]))
		{
			Heading heading;
			heading.level = *level;
			// Get content after ###
			heading.children =
				parseInline (trim (lines[i].substr (static_cast<std::size_t> (*level))), owner);
			blocks.emplace_back (std::move (heading));
			++i;
			continue;
		}

		// Check for thematic break
		if (isThematicBreak (lines[i]))
		{
			blocks.emplace_back (ThematicBreak {});
			++i;
			continue;
		}

		// Check for blockquote
		if (isQuoteLine (lines[i]))
		{
			// Collect all consecutive blockquote lines
			std::size_t start = i;
			while (i < lines.size ())
			{
				if (isQuoteLine (lines[i]))
				{
					++i;
					continue;
				}

				// A blank line only continues the quote when another quote line follows.
				if (isBlank (lines[i]) && i + 1 < lines.size () && isQuoteLine (lines[i + 1]))
				{
					++i;
					continue;
				}

				// Lazy continuation: an unmarked line continues the quote's open
				// paragraph as long as it does not start a new block.
				if (!isBlank (lines[i]) && !startsBlock (lines[i]))
				{
					++i;
					continue;
				}

				break;
			}

			Blockquote bq;
			bq.children = parseBlockquote (lines, start, i, owner, depth);
			blocks.emplace_back (std::move (bq));
			continue;
		}

		// Check for table
		if (i + 1 < lines.size () && isTableRow (lines[i]) && isTableSeparator (lines[i + 1]))
		{
			if (auto consumed = parseTable (lines, i, blocks, owner))
			{
				i += *consumed;
				continue;
			}
		}

		// Check for list
		if (auto consumed = parseList (lines, i, blocks, owner, depth))
		{
			i += *consumed;
			continue;
		}

		// Otherwise, it's a paragraph
		// Collect consecutive non-empty, non-block lines into a paragraph
		Paragraph para;
		std::vector<std::string_view> paraLines;
		bool firstLine = true;
		while (i < lines.size ())
		{
			auto current = lines[i];
			auto currentTrimmed = trim (current);

			// Stop at empty line
			if (currentTrimmed.empty ())
				break;

			// The first line always belongs to this paragraph: all block starts were
			// handled above, so refusing to consume it would make no progress.
			if (!firstLine && startsBlock (current))
				break;

			paraLines.emplace_back (trimStart (current));
			firstLine = false;
			++i;
		}

		para.children = parseInline (paraLines, owner);
		if (!para.children.empty ())
			blocks.emplace_back (std::move (para));
	}
}

//------------------------------------------------------------------------
} // namespace

//------------------------------------------------------------------------
std::shared_ptr<const Document> Document::create (std::string_view source)
{
	return create (std::string (source));
}

//------------------------------------------------------------------------
std::shared_ptr<const Document> Document::create (const char* source)
{
	return create (std::string_view {source != nullptr ? source : ""});
}

//------------------------------------------------------------------------
std::shared_ptr<const Document> Document::create (std::string&& source)
{
	auto buffer = std::make_shared<const std::string> (std::move (source));
	auto doc = std::make_shared<Document> ();
	doc->source = buffer;

	auto lines = splitLines (*buffer);
	parseBlocks (lines, doc->blocks, buffer);

	return doc;
}

//------------------------------------------------------------------------
} // namespace Markdown
