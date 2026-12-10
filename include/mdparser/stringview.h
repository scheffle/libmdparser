#pragma once

#include <cstddef>
#include <memory>
#include <ostream>
#include <string>
#include <string_view>
#include <utility>

//------------------------------------------------------------------------
namespace Markdown {

//------------------------------------------------------------------------
/** A view of a substring of a Document's source that keeps the source alive.
 *
 *	Copying a StringView is cheap: it copies the shared ownership of the source buffer and the
 *	view. A copied StringView, and any node that contains one, therefore remains valid after the
 *	Document that produced it has been destroyed.
 *
 *	`view()` returns a borrowed `std::string_view`. It is valid for as long as at least one
 *	StringView owning the same source is alive (or the owning Document still exists). Do not
 *	retain that raw view beyond the lifetime of the StringView it was taken from.
 */
class StringView
{
public:
	StringView () = default;
	StringView (std::shared_ptr<const std::string> owner, std::string_view value)
	: owner (std::move (owner)), value (value)
	{
	}

	/** A borrowed view of the text. See the class comment for lifetime rules. */
	[[nodiscard]] std::string_view view () const { return value; }
	/** A copy of the text, independent of the source buffer. */
	[[nodiscard]] std::string str () const { return std::string (value); }

	[[nodiscard]] bool empty () const { return value.empty (); }
	[[nodiscard]] std::size_t size () const { return value.size (); }

	friend bool operator== (const StringView& lhs, const StringView& rhs)
	{
		return lhs.value == rhs.value;
	}
	friend bool operator!= (const StringView& lhs, const StringView& rhs)
	{
		return lhs.value != rhs.value;
	}
	friend bool operator== (const StringView& lhs, std::string_view rhs)
	{
		return lhs.value == rhs;
	}
	friend bool operator!= (const StringView& lhs, std::string_view rhs)
	{
		return lhs.value != rhs;
	}
	friend bool operator== (std::string_view lhs, const StringView& rhs)
	{
		return lhs == rhs.value;
	}
	friend bool operator!= (std::string_view lhs, const StringView& rhs)
	{
		return lhs != rhs.value;
	}

	friend std::ostream& operator<< (std::ostream& stream, const StringView& text)
	{
		return stream << text.value;
	}

private:
	/** The source buffer that `value` points into. */
	std::shared_ptr<const std::string> owner;
	/** The substring of `owner`, or an empty view. */
	std::string_view value;
};

//------------------------------------------------------------------------
} // Markdown
