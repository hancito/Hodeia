#pragma once

#include <QByteArray>
#include <QCryptographicHash>
#include <QFile>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QUrl>

class QNetworkAccessManager;
class QNetworkReply;

/// Downloads one file whose size and SHA-256 are known beforehand.
///
/// The bytes go to "<path>.part", renamed to path only once the size and the
/// SHA-256 match: path is never an incomplete or unverified file, and the
/// file it replaces stays until then.
///
/// A .part left by an interruption (network, pause(), app closed) is resumed
/// by the next start(): its bytes are hashed again, then only the missing
/// ones are requested.  If the resumed file turns out wrong (corrupted
/// .part), it is downloaded again once from the beginning.
///
/// Asynchronous, in the thread it lives in (the hash of a .part is computed
/// in slices, not to freeze the UI).  One download at a time.
class FileDownloader : public QObject {
  Q_OBJECT

public:
  struct Item {
    QUrl url;
    QString path; // final file; its folder is created
    qint64 size = 0;
    QByteArray sha256; // hexadecimal
  };

  explicit FileDownloader(QObject *parent = nullptr);
  /// Keeps the .part of a running download.
  ~FileDownloader() override;

  bool running() const { return m_state != State::Idle; }
  /// Of the last started item.
  QString filePath() const { return m_item.path; }
  qint64 received() const { return m_received; }
  double progress() const;

  static QString partPath(const QString &path);
  /// Size of the .part left for @p path, 0 if none.
  static qint64 partialSize(const QString &path);

  /// Ends with finished() or failed(), unless paused or canceled.  failed()
  /// may be emitted before this returns.  Ignored during a download.
  void start(const Item &item);
  /// Stop, keeping the .part for a later start().  No signal.
  void pause();
  /// Stop and delete the .part.  No signal.
  void cancel();

signals:
  /// At most one per 0.1 %.
  void progressChanged();
  /// The verified file is at filePath().
  void finished();
  /// The .part is kept if it can be resumed (network error, full disk),
  /// deleted if it cannot (not the expected file).
  void failed(const QString &error);

private:
  enum class State { Idle, Hashing, Downloading };
  enum class Part { Keep, Delete };

  void hashPart();
  void request();
  /// Check the status and the headers, once, before the first byte is used.
  bool acceptResponse();
  void readChunk();
  void onReplyFinished();
  void verify();
  void setReceived(qint64 received);
  void stop(Part part);
  void fail(const QString &error, Part part);
  void failWrongFile();
  void failWrite();

  Item m_item;
  State m_state = State::Idle;
  bool m_resumed = false;  // holds bytes of a previous .part
  bool m_accepted = false; // see acceptResponse()
  qint64 m_received = 0;   // bytes in the .part, all hashed
  qint64 m_notified = 0;   // m_received at the last progressChanged()
  QFile m_file;
  QCryptographicHash m_hash{QCryptographicHash::Sha256};
  QTimer m_hashTimer;
  QNetworkAccessManager *m_network = nullptr;
  QPointer<QNetworkReply> m_reply;
};
