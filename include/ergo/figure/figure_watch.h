#pragma once
/// ergo_figure — 書き出されたファイルの見張り。
///
/// ファイルを 1 つ見るか、 フォルダを見ていちばん新しい .ergofig を選ぶ。 ブラウザで保存
/// すると名前に (1) などが付くので、 フォルダのほうが楽に使える。 書いている途中の物を
/// 読まないよう、 大きさと時刻が 2 回続けて同じになってから渡す。

#include <cstdint>
#include <string>

namespace ergo::figure {

class FigureWatch {
public:
    /// `path` はファイルかフォルダ。 `prefix` はフォルダのとき、 名前の頭 (空 = すべて)。
    explicit FigureWatch(std::string path = {}, std::string prefix = {});

    /// 前に渡した物から変わっていれば true と、 読むファイルの名前。 何度呼んでもよい。
    bool poll(std::string& changed);

    const std::string& path() const { return path_; }

private:
    struct Seen {
        std::string    file;
        std::uintmax_t size = 0;
        std::int64_t   time = 0;
        bool operator==(const Seen& o) const { return file == o.file && size == o.size && time == o.time; }
    };
    bool look(Seen& out) const;

    std::string path_, prefix_;
    Seen        last_, given_;
};

}  // namespace ergo::figure
