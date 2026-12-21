// Memory layouts of the two firmwares this program edits, transcribed from the firmware
// author's CHIRP drivers:
//   F4HWN v4.3         UV-K5 with the DP32G030 chip      (uvk5_egzumer_f4hwn_ver_4_3_0.py)
//   F4HWN Fusion v7.0  UV-K5 V3 / UV-K1, PY32F071 chip   (f4hwn.chirp.v7.0.0.py)
// A memory image belongs to one of them; which one is told from its size.
#pragma once
#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariant>

namespace k5 {

enum class Model { None, V43, Fusion7 };

// The layout a radio announcing this firmware name uses; None if it cannot be edited.
Model modelForFirmware(const QString &firmware);
inline bool firmwareSupported(const QString &firmware) { return modelForFirmware(firmware) != Model::None; }
// The layout of an image, from its size; None if it is not a memory image.
Model modelOf(const QByteArray &image);
QString modelName(Model model);         // "F4HWN v4.3", "F4HWN Fusion v7.0"
int memSize(Model model);               // bytes in an image
int channelCount(Model model);
inline int channelCount(const QByteArray &image) { return channelCount(modelOf(image)); }
int scanListCount(Model model);         // 3, or 24
// How much memory to read from a radio with this firmware. For a firmware this
// program cannot edit that is the first 8 KiB, kept only as a backup.
int readSizeForFirmware(const QString &firmware);
// An image with no channels and the settings of defaults.inc (or defaults_fusion7.inc).
// Everything else is erased (FF), and the firmware uses its own default for what is not set.
QByteArray blankImage(Model model = Model::V43);

struct Channel {
    bool empty = true;
    quint32 freq = 0;       // in 10 Hz units
    quint32 offset = 0;     // in 10 Hz units
    int shift = 0;          // 0 none, 1 plus, 2 minus
    int rxToneType = 0;     // 0 none, 1 CTCSS, 2 DCS, 3 DCS inverted
    int rxToneCode = 0;     // index into ctcssTones() or dcsCodes()
    int txToneType = 0;
    int txToneCode = 0;
    int modulation = 0;     // index into modulationNames()
    bool narrow = false;
    int power = 0;          // index into powerNames()
    int step = 0;           // index into stepsKHz()
    int scrambler = 0;      // index into scramblerNames(); v4.3 only
    bool txLock = false;
    bool busyLock = false;
    bool reverse = false;
    int pttId = 0;          // index into pttIdNames()
    bool dtmfDecode = false;
    int scanLists = 0;      // v4.3: bit 0 = list 1, bit 1 = list 2, bit 2 = list 3
    int scanList = 0;       // Fusion: 0 none, 1-24 that list, 25 every list
    int compander = 0;      // index into companderNames()
    QString name;

    bool operator==(const Channel &) const = default;
};

Channel decodeChannel(const QByteArray &image, int index);
// Writes the channel, keeping bits this program does not understand, and sets
// the band marker from the frequency. An empty channel is erased.
void encodeChannel(QByteArray &image, int index, const Channel &channel);
// Human-readable reasons why the stored channel looks damaged; empty if fine.
QStringList channelProblems(const QByteArray &image, int index);
// Band number the firmware expects for this frequency, or -1 if out of range.
int bandForFrequency(quint32 freq10Hz);
// Everything the image stores for one channel, for comparing two images.
QByteArray channelBytes(const QByteArray &image, int index);
constexpr int NameLength = 10;
constexpr int ScanListAll = 25;         // Channel::scanList value for "every list"
// What a channel's scan list can be on a Fusion image, by Channel::scanList value:
// "", "1" (or "1 ABC" when the list has a name) ... "24", "ALL".
QStringList scanListChoices(const QByteArray &image);

const QList<double> &ctcssTones();
const QList<int> &dcsCodes();
const QList<double> &stepsKHz();
const QStringList &modulationNames();
const QStringList &powerNames();
const QStringList &scramblerNames();
const QStringList &pttIdNames();
const QStringList &companderNames();
QString toneText(int type, int code);            // "", "88.5", "D023N", "D023I"
bool parseTone(const QString &text, int &type, int &code);
QStringList allToneTexts();

struct Setting {
    enum Kind { List, Bool, Int, Text };
    QString id;
    QString group;
    QString label;
    Kind kind = List;
    QStringList options;    // List: position = stored value
    int min = 0, max = 0, step = 1;   // Int
    int maxLength = 0;      // Text
    QString allowedChars;   // Text: empty = printable ASCII
    int channelsFrom = -1;  // List that picks a channel: the options from this position on are the channels, in order
    bool namesScanLists = false;   // List that picks a scan list: its first options are the lists, in order
    bool refersToNames() const { return channelsFrom >= 0 || namesScanLists; }
};

const QList<Setting> &settings(Model model);
const Setting *findSetting(Model model, const QString &id);
// What to show for one option of a List setting. For a setting that picks a channel that
// is the option with the channel's name from the image, as in "Channel M12  PMR 12", and for
// one that picks a scan list the option with the list's name, as in "List 2  RPT".
QString settingOptionText(const QByteArray &image, const Setting &setting, int option);
// List -> int position (-1 if the stored value is not in the list), Bool -> bool,
// Int -> int, Text -> QString.
QVariant settingValue(const QByteArray &image, const QString &id);
// Returns false and leaves the image untouched if the value is not acceptable.
bool setSettingValue(QByteArray &image, const QString &id, const QVariant &value);

} // namespace k5
