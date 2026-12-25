/* WrappedText.cpp
Copyright (c) 2014-2020 by Michael Zahniser

Endless Sky is free software: you can redistribute it and/or modify it under the
terms of the GNU General Public License as published by the Free Software
Foundation, either version 3 of the License, or (at your option) any later version.

Endless Sky is distributed in the hope that it will be useful, but WITHOUT ANY
WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
PARTICULAR PURPOSE. See the GNU General Public License for more details.

You should have received a copy of the GNU General Public License along with
this program. If not, see <https://www.gnu.org/licenses/>.
*/

#include "WrappedText.h"

#include "../LanguagePacks.h"
#include "DisplayText.h"
#include "Font.h"
#include "Utf8.h"

#include <cstring>

using namespace std;

namespace {
	// Whether the code point is an ideograph or other character that appears in
	// runs without spaces, i.e. CJK text. For such text, every character is its
	// own potential line break opportunity.
	bool IsCJKIdeograph(uint32_t codepoint)
	{
		return (codepoint >= 0x2E80 && codepoint <= 0x2FDF) // Radicals and CJK symbols.
			|| (codepoint >= 0x3000 && codepoint <= 0x30FF) // CJK punctuation, kana.
			|| (codepoint >= 0x3100 && codepoint <= 0x9FFF) // Ideographs and their extensions.
			|| (codepoint >= 0xF900 && codepoint <= 0xFAFF) // Compatibility ideographs.
			|| (codepoint >= 0xFF00 && codepoint <= 0xFF60) // Fullwidth and halfwidth forms.
			|| (codepoint >= 0x20000 && codepoint <= 0x2FA1F); // Supplementary ideographs.
	}

	// Whether the code point may not begin a line (e.g. closing punctuation).
	bool IsNoStartCodepoint(uint32_t codepoint)
	{
		switch(codepoint)
		{
			// CJK closing punctuation.
			case U'。': case U'、': case U'，': case U'．': case U'：': case U'；':
			case U'？': case U'！': case U'）': case U'」': case U'』': case U'】':
			case U'》': case U'’': case U'”': case U'℃': case U'％':
			// ASCII closing punctuation.
			case U'.': case U',': case U';': case U':': case U'?': case U'!':
			case U')': case U']': case U'}': case U'>':
				return true;
			default:
				return false;
		}
	}

	// Whether the code point may not end a line (e.g. opening punctuation).
	bool IsNoEndCodepoint(uint32_t codepoint)
	{
		switch(codepoint)
		{
			// CJK opening punctuation.
			case U'（': case U'「': case U'『': case U'【': case U'《': case U'‘': case U'“':
			// ASCII opening punctuation.
			case U'(': case U'[': case U'{': case U'<':
				return true;
			default:
				return false;
		}
	}

	// Whether a line break may be placed between two code points. Plain text
	// only breaks at spaces, while CJK text breaks between characters.
	bool IsBreakBoundary(uint32_t previous, uint32_t current)
	{
		if(previous <= ' ' || current <= ' ')
			return false;
		if(!IsCJKIdeograph(previous) && !IsCJKIdeograph(current))
			return false;
		if(IsNoStartCodepoint(current) || IsNoEndCodepoint(previous))
			return false;
		return true;
	}
}



WrappedText::WrappedText(const Font &font)
{
	SetFont(font);
}



void WrappedText::SetAlignment(Alignment align)
{
	alignment = align;
}



// Set the truncate mode.
void WrappedText::SetTruncate(Truncate trunc)
{
	truncate = trunc;
}



// Set the wrap width. This does not include any margins.
int WrappedText::WrapWidth() const
{
	return wrapWidth;
}



void WrappedText::SetWrapWidth(int width)
{
	wrapWidth = width;
}



// Set the font to use. This will also set sensible defaults for the tab
// width, line height, and paragraph break. You must specify the wrap width
// and the alignment separately.
void WrappedText::SetFont(const Font &font)
{
	this->font = &font;

	space = font.Space();
	SetTabWidth(4 * space);
	SetLineHeight(font.Height() * 120 / 100);
	SetParagraphBreak(font.Height() * 40 / 100);
}



// Set the width in pixels of a single '\t' character.
int WrappedText::TabWidth() const
{
	return tabWidth;
}



void WrappedText::SetTabWidth(int width)
{
	tabWidth = width;
}



// Get the height in pixels of one line of text within a paragraph.
int WrappedText::LineHeight() const
{
	return lineHeight;
}



void WrappedText::SetLineHeight(int height)
{
	lineHeight = height;
}



// Get the extra spacing in pixels to be added in between paragraphs.
int WrappedText::ParagraphBreak() const
{
	return paragraphBreak;
}



void WrappedText::SetParagraphBreak(int height)
{
	paragraphBreak = height;
}



// Get the word positions when wrapping the given text. The coordinates
// always begin at (0, 0).
void WrappedText::Wrap(const string &str)
{
	SetText(str.data(), str.length());

	Wrap();
}



void WrappedText::Wrap(const char *str)
{
	SetText(str, strlen(str));

	Wrap();
}



/// Get the height of the wrapped text.
/// With trailingBreak, include a paragraph break after the text.
int WrappedText::Height(bool trailingBreak) const
{
	if(!height)
		return 0;
	return height + trailingBreak * paragraphBreak;
}



// Return the width of the longest line of the wrapped text.
int WrappedText::LongestLineWidth() const
{
	return longestLineWidth;
}



// Draw the text.
void WrappedText::Draw(const Point &topLeft, const Color &color) const
{
	if(words.empty())
		return;

	scrollY.Step();

	if(truncate == Truncate::NONE)
	{
		double maxY = visibleHeight + topLeft.Y() - font->Height();
		for(const Word &w : words)
		{
			Point pos = w.Pos() + topLeft;
			if(visibleHeight != -1)
			{
				pos.Y() -= scrollY.AnimatedValue();
				if(pos.Y() < topLeft.Y() || pos.Y() > maxY)
					continue;
			}
			// The buffer was already translated line-by-line in SetText, so the
			// words are views into translated text: draw them raw. Routing them
			// through Font::Draw would translate each word AGAIN - single-word
			// dictionary keys would replace matching words inside untranslated
			// prose (the "every word matched" bug).
			font->DrawAliasedRaw(string(text.data() + w.Index(), w.Length()), pos.X(), pos.Y(), color);
		}

	}

	else
	{
		// Currently, we only apply truncation to a line if it contains a single word.
		int h = words[0].y - 1;
		for(size_t i = 0; i < words.size(); ++i)
		{
			const Word &w = words[i];
			const string word(text.data() + w.Index(), w.Length());
			// Raw drawing (see above): the word comes from the already-
			// translated buffer, so translating it again would replace
			// single-word dictionary keys inside prose. The word position must
			// include topLeft: w.Pos() is relative to the text origin, not the
			// screen (its omission shifted every truncated-Draw dialog right
			// and down by the text-rect offset).
			Point pos = w.Pos() + topLeft;
			if(h == w.y && (i != words.size() - 1 && w.y == words[i + 1].y))
				font->DrawAliasedRaw(word, pos.X(), pos.Y(), color);
			else
			{
				int width = -1;
				const DisplayText truncated({word, {wrapWidth, truncate}});
				font->DrawAliasedRaw(font->TruncateText(truncated, width),
					pos.X(), pos.Y(), color);
			}
			h = w.y;
		}
	}
}



void WrappedText::SetVisibleHeight(int height)
{
	if(height > Height() || height < 0)
		visibleHeight = -1;
	else if(height < font->Height())
		visibleHeight = font->Height();
	else
		visibleHeight = height;
}



int WrappedText::VisibleHeight() const
{
	return visibleHeight == -1 ? Height() : visibleHeight;
}



void WrappedText::SetScroll(int offsetY)
{
	if(offsetY < 0)
		scrollY = 0;
	else if(offsetY > height - visibleHeight)
		scrollY = height - visibleHeight;
	else
		scrollY = offsetY;
}



size_t WrappedText::Word::Index() const
{
	return index;
}



size_t WrappedText::Word::Length() const
{
	return length;
}



Point WrappedText::Word::Pos() const
{
	return Point(x, y);
}



void WrappedText::SetText(const char *it, size_t length)
{
	// Clear any previous word-wrapping data. It becomes invalid as soon as the
	// underlying text buffer changes.
	words.clear();

	// Display-only language hook: translate the whole string before it is split
	// into words, so the wrapped text is measured and drawn in the target
	// language. This buffer is used for display only; no stored string or game
	// logic is affected. Dictionary keys are single lines, so a multi-line
	// string (help dialogs, composed warnings) is translated line by line:
	// its stable lines match keys, dynamic lines pass through.
	const string source(it, length);
	if(source.find('\n') == string::npos)
	{
		const string &translated = LanguagePacks::Translate(source);
		text.assign(translated.data(), translated.length());
	}
	else
	{
		text.clear();
		size_t start = 0;
		while(start <= source.size())
		{
			const size_t nl = source.find('\n', start);
			if(nl == string::npos)
			{
				text += LanguagePacks::Translate(source.substr(start));
				break;
			}
			text += LanguagePacks::Translate(source.substr(start, nl - start));
			text += '\n';
			start = nl + 1;
		}
	}
}



void WrappedText::Wrap()
{
	height = 0;
	longestLineWidth = 0;

	if(text.empty() || !font)
		return;

	// Do this as a finite state machine.
	Word word;
	// The last code point of the current word, used for CJK line breaking.
	uint32_t lastCodepoint = 0;
	bool traversingWord = false;
	bool currentLineHasWords = false;

	// Keep track of how wide the current line is. This is just so we know how
	// much extra space must be allotted by the alignment code.
	int lineWidth = 0;
	// This is the index in the "words" vector of the first word on this line.
	size_t lineBegin = 0;

	// TODO: handle single words that are longer than the wrap width. Right now
	// they are simply drawn un-broken, and thus extend beyond the margin.
	// TODO: break words at hyphens, or even do automatic hyphenation. This
	// would require a different format for the buffer, though, because it means
	// inserting '\0' characters even where there is no whitespace.

	// Iterate over the code points of the text, so that multi-byte characters
	// are handled as a whole.
	size_t pos = 0;
	while(pos < text.size())
	{
		const size_t codepointStart = pos;
		const uint32_t codepoint = Utf8::DecodeCodePoint(text, pos);

		// Whitespace signals a word end - mark it and wrap the text if needed.
		if(codepoint <= ' ' && traversingWord)
		{
			traversingWord = false;
			// Record the word's byte length and measure its width. Words keep
			// explicit lengths instead of null terminators, so no bytes of the
			// text are ever overwritten at a word boundary.
			word.length = codepointStart - word.index;
			const int width = font->WidthRawString(text.data() + word.index, word.length);
			if(word.x + width > wrapWidth)
			{
				// If adding this word would overflow the length of the line,
				// this word will be the first on the next line.
				word.y += lineHeight;
				word.x = 0;

				// Adjust the spacing of words in the now-complete line.
				AdjustLine(lineBegin, lineWidth, false);
			}
			// Store this word, then advance the x position to the end of it.
			words.push_back(word);
			word.x += width;
			// Keep track of how wide this line is now that this word is added.
			lineWidth = word.x;
		}

		// CJK text has no spaces between words: a line break opportunity exists
		// between two ideographs, and at the boundary between CJK text and
		// other text. Break the current word before this code point. The code
		// point itself is left intact: it starts the next word (recorded below).
		if(traversingWord && codepoint > ' ' && IsBreakBoundary(lastCodepoint, codepoint))
		{
			traversingWord = false;
			word.length = codepointStart - word.index;
			const int width = font->WidthRawString(text.data() + word.index, word.length);
			if(word.x + width > wrapWidth)
			{
				word.y += lineHeight;
				word.x = 0;

				AdjustLine(lineBegin, lineWidth, false);
			}
			words.push_back(word);
			word.x += width;
			lineWidth = word.x;
		}

		// If that whitespace was a newline, we must handle that, too.
		if(codepoint == '\n')
		{
			// The next word will begin on a new line.
			word.y += lineHeight + paragraphBreak;
			word.x = 0;

			// Adjust the word spacings on the now-completed line.
			AdjustLine(lineBegin, lineWidth, true);
			currentLineHasWords = false;
		}
		// Otherwise, whitespace just adds to the x position.
		else if(codepoint <= ' ')
			word.x += Space(codepoint);
		// If we've reached the start of a new word, remember where it begins.
		else if(!traversingWord)
		{
			traversingWord = true;
			currentLineHasWords = true;
			word.index = codepointStart;
		}

		if(codepoint > ' ')
			lastCodepoint = codepoint;
	}

	// Handle the final word.
	if(traversingWord)
	{
		word.length = text.size() - word.index;
		const int width = font->WidthRawString(text.data() + word.index, word.length);
		if(word.x + width > wrapWidth)
		{
			// If adding this word would overflow the length of the line,
			// this final word will be the first (and only) on the next line.
			word.y += lineHeight;
			word.x = 0;

			// Adjust the spacing of words in the now-complete line.
			AdjustLine(lineBegin, lineWidth, false);
		}
		// Store this word, then advance the x position to the end of it.
		words.push_back(word);
		word.x += width;
		// Keep track of how wide this line is now that this word is added.
		lineWidth = word.x;
	}
	// Advance line if we need to.
	if(currentLineHasWords)
		word.y += lineHeight + paragraphBreak;

	// Adjust the spacing of words in the final line of text.
	AdjustLine(lineBegin, lineWidth, true);

	// We have over-calculated the actual height by an extra paragraph break,
	// so subtract that.
	height = max(0, word.y - paragraphBreak);
}



void WrappedText::AdjustLine(size_t &lineBegin, int &lineWidth, bool isEnd)
{
	int wordCount = static_cast<int>(words.size() - lineBegin);
	int extraSpace = wrapWidth - lineWidth;

	if(lineWidth > longestLineWidth)
		longestLineWidth = lineWidth;

	// Figure out how much space is left over. Depending on the alignment,
	// we will add that space to the left, to the right, to both sides, or to
	// the space in between the words. Exception: the last line of a "justified"
	// paragraph is left aligned, not justified.
	if(alignment == Alignment::JUSTIFIED && !isEnd && wordCount > 1)
	{
		for(int i = 0; i < wordCount; ++i)
			words[lineBegin + i].x += extraSpace * i / (wordCount - 1);
	}
	else if(alignment == Alignment::CENTER || alignment == Alignment::RIGHT)
	{
		int shift = (alignment == Alignment::CENTER) ? extraSpace / 2 : extraSpace;
		for(int i = 0; i < wordCount; ++i)
			words[lineBegin + i].x += shift;
	}

	lineBegin = words.size();
	lineWidth = 0;
}



int WrappedText::Space(char c) const
{
	return (c == ' ') ? space : (c == '\t') ? tabWidth : 0;
}