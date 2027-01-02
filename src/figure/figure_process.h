#pragma once
// 道具を 1 つ起動して、 終わるまで待つ。 シェルは通さない。

#include <string>
#include <vector>

namespace ergo::figure::detail {

/// 終了コード。 起動できなければ -1。 標準出力と標準エラーは `log_path` へ。
int run_process(const std::string& program, const std::vector<std::string>& args, const std::string& log_path);

}  // namespace ergo::figure::detail
