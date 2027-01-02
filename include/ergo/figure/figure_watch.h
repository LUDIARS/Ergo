#pragma once
/// ergo_figure — 書き出されたファイルの見張り。
///
/// ファイルを 1 つ見るか、 フォルダを見ていちばん新しい .ergofig か .fig を選ぶ。 ブラウザで
/// 保存すると名前に (1) などが付くので、 フォルダのほうが楽に使える。 書いている途中の物を
/// 読まないよう、 大きさと時刻が 2 回続けて同じになってから渡す。
///
/// .fig は別のソフトも使う名前なので、 先頭が EFIG でない物は選ばない。 新しくても、 その
/// 後ろにある自分たちのファイルを隠さない。

#include <cstdint>
#include <string>
#include <vector>

namespace ergo::figure {

class FigureWatch {
public:
    /// `path` はファイルかフォルダ。 `prefix` はフォルダのとき、 名前の頭 (空 = すべて)。
    explicit FigureWatch(std::string path = {}, std::string prefix = {});

    /// 前に渡した物から変わっていれば true と、 読むファイルの名前。 何度呼んでもよい。
    bool poll(std::string& changed);

    /// 別のソフトの .fig だったので選ばなかったファイル。 同じ物は 1 度だけ返す。
    std::vector<std::string> take_ignored();

    const std::string& path() const { return path_; }

private:
    struct Seen {
        std::string    file;
        std::uintmax_t size = 0;
        std::int64_t   time = 0;
        bool operator==(const Seen& o) const { return file == o.file && size == o.size && time == o.time; }
    };
    bool look(Seen& out, std::vector<Seen>& foreign) const;

    std::string path_, prefix_;
    Seen        last_, given_;
    std::vector<Seen>        foreign_, told_;  ///< 前に見た時の別のソフトの物、 もう知らせた物
    std::vector<std::string> ignored_;
};

}  // namespace ergo::figure
