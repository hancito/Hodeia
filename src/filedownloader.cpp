#include "filedownloader.h"

#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QStorageInfo>

namespace {

constexpr int kStallTimeoutMs = 60000; // without receiving anything
constexpr qint64 kDiskMargin = 200LL * 1024 * 1024;
constexpr qint64 kHashSlice = 4LL * 1024 * 1024;

int httpStatus(const QNetworkReply *reply) {
  return reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
}

} // namespace

FileDownloader::FileDownloader(QObject *parent)
    : QObject(parent), m_network(new QNetworkAccessManager(this)) {
  m_hashTimer.setInterval(0);
  connect(&m_hashTimer, &QTimer::timeout, this, &FileDownloader::hashPart);
}

FileDownloader::~FileDownloader() { stop(Part::Keep); }

QString FileDownloader::partPath(const QString &path) {
  return path + QStringLiteral(".part");
}

qint64 FileDownloader::partialSize(const QString &path) {
  const QFileInfo info(partPath(path));
  return info.isFile() ? info.size() : 0;
}

double FileDownloader::progress() const {
  return m_item.size > 0 ? double(m_received) / double(m_item.size) : 0;
}

void FileDownloader::start(const Item &item) {
  if (running())
    return;
  m_item = item;
  m_item.sha256 = m_item.sha256.toLower();
  m_received = 0;
  m_notified = 0;
  m_resumed = false;
  m_hash.reset();
  m_file.setFileName(partPath(m_item.path));

  // Never download what cannot be verified.
  if (!m_item.url.isValid() || m_item.path.isEmpty() || m_item.size <= 0 ||
      m_item.sha256.size() != 64)
    return fail(tr("The file to download is not valid."), Part::Keep);

  const QString dir = QFileInfo(m_item.path).absolutePath();
  if (!QDir().mkpath(dir))
    return fail(tr("Cannot create the folder %1.").arg(dir), Part::Keep);

  qint64 present = partialSize(m_item.path);
  if (present > m_item.size) { // another file's
    if (!m_file.remove())
      return failWrite();
    present = 0;
  }
  const QStorageInfo storage(dir);
  if (present < m_item.size && storage.isValid() &&
      storage.bytesAvailable() - kDiskMargin < m_item.size - present)
    return fail(tr("Not enough disk space for the download."), Part::Keep);

  // ReadWrite creates the file and keeps its content.
  if (!m_file.open(QIODevice::ReadWrite))
    return failWrite();
  m_resumed = present > 0;
  if (m_resumed) {
    m_state = State::Hashing;
    m_hashTimer.start();
  } else {
    request();
  }
  emit progressChanged();
}

void FileDownloader::hashPart() {
  const QByteArray data = m_file.read(kHashSlice);
  if (data.isEmpty()) {
    if (m_file.error() != QFileDevice::NoError)
      return fail(
          tr("Cannot read the partial download: %1").arg(m_file.errorString()),
          Part::Keep);
    m_hashTimer.stop();
    if (m_received == m_item.size)
      verify();
    else
      request();
    return;
  }
  m_hash.addData(data);
  setReceived(m_received + data.size());
}

void FileDownloader::request() {
  m_state = State::Downloading;
  m_accepted = false;
  QNetworkRequest request(m_item.url);
  request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("HodeIA"));
  // The published bytes, not a compressed form: offsets must match.
  request.setRawHeader("Accept-Encoding", "identity");
  if (m_received > 0)
    request.setRawHeader("Range",
                         "bytes=" + QByteArray::number(m_received) + "-");
  request.setTransferTimeout(kStallTimeoutMs);
  m_reply = m_network->get(request);
  connect(m_reply, &QNetworkReply::readyRead, this, &FileDownloader::readChunk);
  connect(m_reply, &QNetworkReply::finished, this,
          &FileDownloader::onReplyFinished);
}

bool FileDownloader::acceptResponse() {
  if (m_accepted)
    return true;
  const int status = httpStatus(m_reply);
  if (status == 206 && m_received > 0) {
    static const QRegularExpression re(
        QStringLiteral("^bytes (\\d+)-\\d+/(\\d+|\\*)$"));
    const auto m = re.match(
        QString::fromLatin1(m_reply->rawHeader("Content-Range")).trimmed());
    if (!m.hasMatch() || m.captured(1).toLongLong() != m_received ||
        (m.captured(2) != u"*" && m.captured(2).toLongLong() != m_item.size)) {
      failWrongFile();
      return false;
    }
  } else if (status == 200) {
    // Also the answer of a server without Range: the whole file again.
    if (!m_file.resize(0) || !m_file.seek(0)) {
      failWrite();
      return false;
    }
    m_hash.reset();
    m_resumed = false;
    m_received = 0;
    m_notified = 0;
  } else {
    fail(tr("The download failed: %1")
             .arg(QStringLiteral("HTTP %1").arg(status)),
         Part::Keep);
    return false;
  }
  m_accepted = true;
  return true;
}

void FileDownloader::readChunk() {
  // The body of an HTTP error is left to onReplyFinished().
  if (!m_reply || httpStatus(m_reply) >= 400)
    return;
  if (!acceptResponse())
    return;
  const QByteArray data = m_reply->readAll();
  if (m_received + data.size() > m_item.size)
    return failWrongFile();
  // A short write leaves bytes that were not counted: harmless, the next
  // start() hashes what the .part really holds.
  if (m_file.write(data) != data.size())
    return failWrite();
  m_hash.addData(data);
  setReceived(m_received + data.size());
}

void FileDownloader::onReplyFinished() {
  if (!m_reply)
    return;
  const QPointer<QNetworkReply> reply = m_reply;
  const int status = httpStatus(reply);
  const bool ok = reply->error() == QNetworkReply::NoError;
  // What arrived before a cut is kept too.
  if (ok || reply->bytesAvailable() > 0)
    readChunk();
  if (m_reply != reply)
    return; // failed, or stopped by a slot
  // 416: the server's file is shorter than the .part.
  if (status == 416)
    return failWrongFile();
  if (!ok)
    return fail(tr("The download failed: %1").arg(reply->errorString()),
                Part::Keep);
  m_reply = nullptr;
  reply->deleteLater();
  verify();
}

void FileDownloader::verify() {
  if (!m_file.flush())
    return failWrite();
  if (m_received != m_item.size || m_hash.result().toHex() != m_item.sha256) {
    if (!m_resumed)
      return failWrongFile();
    // The .part was corrupted, or another version's: once from scratch.
    qWarning() << "[Download] wrong resumed file, downloading it again:"
               << m_item.path;
    if (!m_file.resize(0) || !m_file.seek(0))
      return failWrite();
    m_hash.reset();
    m_resumed = false;
    m_received = 0;
    m_notified = 0;
    return request();
  }

  m_file.close();
  // rename() does not overwrite.  On failure (file in use on Windows), the
  // complete .part stays: the next start() only has to verify it.
  if (QFile::exists(m_item.path) && !QFile::remove(m_item.path))
    return fail(tr("Cannot replace the file %1.").arg(m_item.path), Part::Keep);
  if (!QFile::rename(partPath(m_item.path), m_item.path))
    return fail(tr("Cannot write the file %1.").arg(m_item.path), Part::Keep);
  m_state = State::Idle;
  qInfo() << "[Download] downloaded and verified:" << m_item.path;
  emit finished();
}

void FileDownloader::setReceived(qint64 received) {
  m_received = received;
  if (m_received - m_notified >= m_item.size / 1000 ||
      m_received == m_item.size) {
    m_notified = m_received;
    emit progressChanged();
  }
}

void FileDownloader::stop(Part part) {
  m_hashTimer.stop();
  if (m_reply) {
    m_reply->disconnect(this);
    m_reply->abort();
    m_reply->deleteLater();
    m_reply = nullptr;
  }
  m_file.close();
  if (part == Part::Delete && !m_file.fileName().isEmpty())
    m_file.remove();
  m_state = State::Idle;
}

void FileDownloader::pause() {
  if (running())
    stop(Part::Keep);
}

void FileDownloader::cancel() {
  if (running())
    stop(Part::Delete);
}

void FileDownloader::fail(const QString &error, Part part) {
  qWarning() << "[Download]" << error;
  stop(part);
  emit failed(error);
}

void FileDownloader::failWrongFile() {
  fail(tr("The downloaded file is not the expected one."), Part::Delete);
}

void FileDownloader::failWrite() {
  fail(tr("Cannot write the download: %1").arg(m_file.errorString()),
       Part::Keep);
}
