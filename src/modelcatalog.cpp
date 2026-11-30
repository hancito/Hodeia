#include "modelcatalog.h"

namespace ModelCatalog {

qint64 Model::size() const {
  qint64 total = 0;
  for (const File &file : files)
    total += file.size;
  return total;
}

Model defaultModel() {
  const QString base = QStringLiteral(
      "https://github.com/hancito/Hodeia/releases/download/models-1/");
  const QString model = QStringLiteral("Qwen3.5-0.8B-UD-Q4_K_XL.gguf");
  const QString mmproj = QStringLiteral("mmproj-BF16.gguf");
  return {QStringLiteral("Qwen3.5-0.8B-UD-Q4_K_XL"),
          {{model, QUrl(base + model), 558772480,
            "3177ebd67afe4438374da19e690bc1b98756f7e0fea9240e1be404336156a7b5"},
           {mmproj, QUrl(base + mmproj), 207346528,
            "d312c4d02fd46eea7a16e4f3bbb58840e6222209322ca1e33ca03247ad8935d6"}}};
}

} // namespace ModelCatalog
