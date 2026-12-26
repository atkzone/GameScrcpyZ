#include "FileSearch.h"

#include <QString>
#include <QStringList>

#include <doctest/doctest.h>

using namespace Qt::StringLiterals;

TEST_CASE("file search: words must all match, alternatives join with or, and not excludes")
{
    const gs::app::FileSearchQuery words(u"img 2024"_s);
    CHECK(words.matches(u"IMG_2024.jpg"_s));
    CHECK(words.matches(u"2024-img.png"_s));
    CHECK_FALSE(words.matches(u"IMG_2023.jpg"_s));
    CHECK_FALSE(words.matches(u"notes.txt"_s));

    const gs::app::FileSearchQuery bars(u"cat | dog"_s);
    CHECK(bars.matches(u"cat.jpg"_s));
    CHECK(bars.matches(u"my_dog.png"_s));
    CHECK_FALSE(bars.matches(u"bird.jpg"_s));

    const gs::app::FileSearchQuery ors(u"cat or dog"_s);
    CHECK(ors.matches(u"cat.jpg"_s));
    CHECK(ors.matches(u"DOG.png"_s));
    CHECK_FALSE(ors.matches(u"bird.jpg"_s));
    CHECK(gs::app::FileSearchQuery(u"cat OR dog"_s).matches(u"dog.png"_s));

    // And binds tighter than or: "a b | c" keeps an "a" that has no "b" only when it has "c".
    const gs::app::FileSearchQuery mixed(u"report 2024 | invoice"_s);
    CHECK(mixed.matches(u"report 2024.pdf"_s));
    CHECK(mixed.matches(u"invoice.pdf"_s));
    CHECK_FALSE(mixed.matches(u"report.pdf"_s));

    const gs::app::FileSearchQuery negated(u"photo not tmp"_s);
    CHECK(negated.matches(u"photo.jpg"_s));
    CHECK_FALSE(negated.matches(u"photo.tmp"_s));
    CHECK_FALSE(negated.matches(u"tmp_photo.jpg"_s));

    const gs::app::FileSearchQuery onlyNot(u"not temp"_s);
    CHECK(onlyNot.matches(u"final.jpg"_s));
    CHECK_FALSE(onlyNot.matches(u"temp.jpg"_s));
}

TEST_CASE("file search: quotes keep a phrase and unmatched quotes do not break the query")
{
    const gs::app::FileSearchQuery phrase(u"\"my file\""_s);
    CHECK(phrase.matches(u"My File 01.txt"_s));
    CHECK_FALSE(phrase.matches(u"my other file.txt"_s));

    const gs::app::FileSearchQuery operators(u"\"or not\""_s);
    CHECK(operators.matches(u"or not.txt"_s));
    CHECK_FALSE(operators.matches(u"just a file.txt"_s));

    const gs::app::FileSearchQuery open(u"\"my file"_s);
    CHECK(open.matches(u"my file.txt"_s));
    CHECK_FALSE(open.matches(u"other.txt"_s));
}

TEST_CASE("file search: Chinese punctuation is read as the ASCII the syntax is written with")
{
    CHECK(gs::app::normalizeFileSearch(u"“my file”"_s) == u"\"my file\""_s);
    CHECK(gs::app::normalizeFileSearch(u"照片｜视频"_s) == u"照片|视频"_s);
    CHECK(gs::app::normalizeFileSearch(u"报告　not　草稿"_s) == u"报告 not 草稿"_s);
    CHECK(gs::app::normalizeFileSearch(u"a（b）"_s) == u"a(b)"_s);

    const gs::app::FileSearchQuery chineseOr(u"照片｜视频"_s);
    CHECK(chineseOr.matches(u"照片.jpg"_s));
    CHECK(chineseOr.matches(u"视频.mp4"_s));
    CHECK_FALSE(chineseOr.matches(u"文档.txt"_s));

    const gs::app::FileSearchQuery chineseAnd(u"报告　2024"_s);
    CHECK(chineseAnd.matches(u"年度报告2024.pdf"_s));
    CHECK_FALSE(chineseAnd.matches(u"年度报告2023.pdf"_s));

    const gs::app::FileSearchQuery chinesePhrase(u"“年度 报告”"_s);
    CHECK(chinesePhrase.matches(u"年度 报告.pdf"_s));
    CHECK_FALSE(chinesePhrase.matches(u"年度报告.pdf"_s));

    const gs::app::FileSearchQuery chineseNot(u"报告 not 草稿"_s);
    CHECK(chineseNot.matches(u"报告.pdf"_s));
    CHECK_FALSE(chineseNot.matches(u"报告草稿.pdf"_s));

    const gs::app::FileSearchQuery mixed(u"发票 | “合同 扫描”"_s);
    CHECK(mixed.matches(u"电子发票.pdf"_s));
    CHECK(mixed.matches(u"合同 扫描01.pdf"_s));
    CHECK_FALSE(mixed.matches(u"合同.pdf"_s));
}

TEST_CASE("file search: an empty query keeps everything and stray operators are ignored")
{
    const gs::app::FileSearchQuery empty(u"   "_s);
    CHECK(empty.isEmpty());
    CHECK(empty.matches(u"anything.txt"_s));

    const gs::app::FileSearchQuery spaces(u"  　 "_s);
    CHECK(spaces.isEmpty());

    const gs::app::FileSearchQuery stray(u"| photo |"_s);
    CHECK(stray.matches(u"photo.jpg"_s));
    CHECK_FALSE(stray.matches(u"notes.txt"_s));

    const gs::app::FileSearch bridge;
    CHECK(bridge.filter(u"photo | note"_s, QStringList{u"photo.jpg"_s, u"notes.txt"_s, u"clip.mp4"_s})
          == QStringList{u"photo.jpg"_s, u"notes.txt"_s});
}
