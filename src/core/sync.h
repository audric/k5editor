// Talking to the radio and writing changes back safely.
#pragma once
#include "f4hwn.h"
#include <QByteArray>
#include <QList>
#include <QString>
#include <functional>
#include <stdexcept>

namespace k5 {

struct RadioError : std::runtime_error {
    explicit RadioError(const QString &what) : std::runtime_error(what.toStdString()) {}
};

class Transport {
public:
    virtual ~Transport() = default;
    virtual void write(const QByteArray &bytes) = 0;
    // Returns whatever arrived, waiting up to timeoutMs; empty on timeout.
    virtual QByteArray read(int timeoutMs) = 0;
    virtual void discardInput() = 0;
};

class Radio {
public:
    using Progress = std::function<void(int done, int total)>;
    explicit Radio(Transport &transport, int timeoutMs = 1500) : m_transport(transport), m_timeoutMs(timeoutMs) {}
    QString hello();                                   // firmware version string
    QByteArray readBlock(quint16 offset, int length);
    // The first `size` bytes of the radio's memory.
    QByteArray readAll(int size, const Progress &progress = {});
    // Refuses anything outside the areas isWritable() allows for that firmware.
    void writeBlock(Model model, quint16 offset, const QByteArray &data);
    void reset();

private:
    QByteArray exchange(const QByteArray &command);
    Transport &m_transport;
    int m_timeoutMs;
    QByteArray m_buffer;
};

// Areas this program may write. Calibration is never written.
//   v4.3:    channels and settings (below 0x1D00) and the F4HWN extra settings (0x1FF2..0x1FF9)
//   Fusion:  channels, names, scan lists and settings (below 0xA178), except the firmware's
//            own version stamp (0xA160..0xA16F), which it uses to convert older settings
bool isWritable(Model model, int offset);
// True if the two images differ somewhere this program never writes, such as calibration.
bool differsOutsideWritable(const QByteArray &a, const QByteArray &b);

struct WriteBlock {
    int offset = 0;
    QByteArray data;
};
// Blocks that turn `base` into `work`, limited to the writable areas. Empty if
// the two are not images for the same firmware.
QList<WriteBlock> planWrites(const QByteArray &base, const QByteArray &work);

struct WriteOptions {
    QString backupDir;
    bool overwriteConflicts = false;
    std::function<void(const QString &stage, int done, int total)> progress;
};
struct WriteResult {
    // WrongFirmware: the radio's firmware can be written, but the image is for the other one.
    enum Status { Ok, NothingToWrite, UnsupportedFirmware, WrongFirmware, Conflict, VerifyFailed };
    Status status = Ok;
    QString firmware;
    QString backupPath;
    QList<int> conflictOffsets;   // blocks the radio changed since `base` was read
    QByteArray radioImage;        // radio memory after the operation
    int blocksWritten = 0;
};
// base: image as last read from the radio; work: the edited image.
WriteResult writeToRadio(Radio &radio, const QByteArray &base, const QByteArray &work,
                         const WriteOptions &options);

} // namespace k5
