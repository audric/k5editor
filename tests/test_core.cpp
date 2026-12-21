#include "f4hwn.h"
#include "fakeradio.h"
#include "presets.h"
#include "protocol.h"
#include "sync.h"
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace k5;

static QByteArray fixture(const char *name) {
    QFile f(QStringLiteral(FIXTURE_DIR "/") + name);
    if (!f.open(QIODevice::ReadOnly)) qFatal("missing fixture %s", name);
    return f.readAll();
}
static QByteArray hex(const char *h) { return QByteArray::fromHex(h); }
// The older tests are all about F4HWN v4.3; the Fusion ones name their sizes.
static const int MemSize = memSize(Model::V43), ChannelCount = channelCount(Model::V43);
static int slotByName(const QByteArray &img, const QString &name) {
    for (int i = 0; i < channelCount(img); ++i)
        if (decodeChannel(img, i).name == name) return i;
    return -1;
}

class TestCore : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { setPresetDirs({QStringLiteral(K5_LISTS_SOURCE_DIR)}); }

    // ---- packets (expected bytes produced by an independent script that was proven against a real radio)
    void helloPacketMatchesKnownBytes() {
        QCOMPARE(buildPacket(helloCommand()), hex("abcd0800026910e644a85a24b9a9dcba"));
    }
    void readPacketMatchesKnownBytes() {
        QCOMPARE(buildPacket(readCommand(0x0e70, 0x80)), hex("abcd0c000d691ce65e9f8d404b0c8224d26edcba"));
    }
    void writePacketMatchesKnownBytes() {
        QCOMPARE(buildPacket(writeCommand(0x0140, hex("0001020304050607"))),
                 hex("abcd14000b6904e66e9005414b0c82241302eb83126912e1b5dfdcba"));
    }
    void resetPacketMatchesKnownBytes() {
        QCOMPARE(buildPacket(resetCommand()), hex("abcd0400cb6914e65bebdcba"));
    }
    void decodesHelloReply() {
        QByteArray buf = hex("abcd2800036930e668a545176f15a3743d30e980166c14e62e910d402135d5401303e980166c14e62e910d4092f9dcba");
        auto p = takePacket(buf);
        QVERIFY(p.has_value());
        QCOMPARE(p->left(14), hex("15052400463448574e2076342e33"));   // 15 05 24 00 "F4HWN v4.3"
        QVERIFY(buf.isEmpty());
    }
    void skipsNoiseBeforePacket() {
        QByteArray buf = hex("aa550200ff00") + buildPacket(helloCommand());
        auto p = takePacket(buf);
        QVERIFY(p.has_value());
        QCOMPARE(*p, helloCommand());
    }
    void incompletePacketIsLeftInBuffer() {
        const QByteArray whole = buildPacket(helloCommand());
        QByteArray buf = whole.left(9);
        QVERIFY(!takePacket(buf).has_value());
        buf += whole.mid(9);
        QVERIFY(takePacket(buf).has_value());
    }

    // ---- channels
    void decodesSimplexChannel() {
        const QByteArray img = fixture("f4hwn_v43.bin");
        const Channel c = decodeChannel(img, 0);
        QVERIFY(!c.empty);
        QCOMPARE(c.name, QString("CH ONE"));
        QCOMPARE(c.freq, 44600625u);
        QCOMPARE(c.shift, 0);
        QCOMPARE(modulationNames().at(c.modulation), QString("FM"));
        QCOMPARE(c.narrow, false);
        QCOMPARE(powerNames().at(c.power), QString("USER"));
        QCOMPARE(stepsKHz().at(c.step), 12.5);
        QCOMPARE(c.scanLists, 1);
    }
    void decodesShiftAndOffset() {
        const QByteArray img = fixture("f4hwn_v43.bin");
        const Channel uhf = decodeChannel(img, slotByName(img, "RPT UHF"));
        QCOMPARE(uhf.shift, 1);
        QCOMPARE(uhf.offset, 160000u);
        const Channel vhf = decodeChannel(img, slotByName(img, "RPT VHF"));
        QCOMPARE(vhf.shift, 2);
        QCOMPARE(vhf.offset, 60000u);
    }
    void decodesModeWidthPowerAndTone() {
        const QByteArray img = fixture("f4hwn_v43.bin");
        const Channel air = decodeChannel(img, slotByName(img, "AIR"));
        QCOMPARE(modulationNames().at(air.modulation), QString("AM"));
        QCOMPARE(air.narrow, true);
        QCOMPARE(powerNames().at(air.power), QString("MID"));
        const Channel tone = decodeChannel(img, slotByName(img, "TONE"));
        QCOMPARE(toneText(tone.txToneType, tone.txToneCode), QString("114.8"));
        QCOMPARE(toneText(tone.rxToneType, tone.rxToneCode), QString(""));
        const Channel dcs = decodeChannel(img, slotByName(img, "DCS"));
        QCOMPARE(toneText(dcs.rxToneType, dcs.rxToneCode), QString("D023N"));
        QCOMPARE(toneText(dcs.txToneType, dcs.txToneCode), QString("D754I"));
        QCOMPARE(modulationNames().at(decodeChannel(img, slotByName(img, "SIDEBAND")).modulation), QString("USB"));
    }
    void decodesErasedSlotAsEmpty() {
        const QByteArray img = fixture("f4hwn_v43.bin");
        QVERIFY(decodeChannel(img, 16).empty);
    }
    void reencodingEveryChannelChangesNothingButBandMarkers() {
        const QByteArray img = fixture("f4hwn_v43.bin");
        QByteArray out = img;
        int used = 0;
        for (int i = 0; i < ChannelCount; ++i) {
            const Channel c = decodeChannel(img, i);
            if (!c.empty) { encodeChannel(out, i, c); ++used; }
        }
        QCOMPARE(used, 10);
        QCOMPARE(out.left(0xd60), img.left(0xd60));            // channel records
        QCOMPARE(out.mid(0xf50), img.mid(0xf50));              // names and the rest
        for (int i = 0; i < ChannelCount; ++i)                 // only the 3 band bits may differ
            QCOMPARE(quint8(out[0xd60 + i]) & 0xf8, quint8(img[0xd60 + i]) & 0xf8);
    }
    void encodeWritesAllFields() {
        QByteArray img = fixture("f4hwn_v43.bin");
        Channel c;
        c.empty = false; c.freq = 14550000; c.offset = 60000; c.shift = 2;
        c.rxToneType = 1; c.rxToneCode = 8; c.txToneType = 2; c.txToneCode = 3;
        c.modulation = 2; c.narrow = true; c.power = 7; c.step = 5; c.scrambler = 2;
        c.txLock = true; c.busyLock = true; c.reverse = true; c.pttId = 3; c.dtmfDecode = true;
        c.scanLists = 5; c.compander = 3; c.name = "TEST";
        encodeChannel(img, 99, c);
        QCOMPARE(decodeChannel(img, 99), c);
        QCOMPARE(img.mid(99 * 16, 16), hex("f003de0060ea0000080321227f070502"));
        QCOMPARE(quint8(img[0xd60 + 99]), quint8(0xba));       // lists 1+3, compander 3, band 2
        QCOMPARE(img.mid(0xf50 + 99 * 16, 16), QByteArray("TEST      ") + QByteArray(6, '\0'));
    }
    void encodeEmptyErasesSlot() {
        QByteArray img = fixture("f4hwn_v43.bin");
        encodeChannel(img, 0, Channel{});
        QCOMPARE(img.mid(0, 16), QByteArray(16, '\xff'));
        QCOMPARE(img.mid(0xf50, 16), QByteArray(16, '\xff'));
        QCOMPARE(quint8(img[0xd60]), quint8(0xe7));
        QVERIFY(decodeChannel(img, 0).empty);
    }
    void encodeKeepsUnknownBits() {
        QByteArray img = fixture("f4hwn_v43.bin");
        img[12] = char(quint8(img[12]) | 0x80);    // unused bit in the power byte
        img[13] = char(quint8(img[13]) | 0xf0);    // unused nibble in the DTMF byte
        Channel c = decodeChannel(img, 0);
        c.power = 6;
        encodeChannel(img, 0, c);
        QCOMPARE(decodeChannel(img, 0).power, 6);
        QCOMPARE(quint8(img[12]) & 0x80, 0x80);
        QCOMPARE(quint8(img[13]) & 0xf0, 0xf0);
    }
    void longNameIsCutToTenCharacters() {
        QByteArray img = fixture("f4hwn_v43.bin");
        Channel c = decodeChannel(img, 0);
        c.name = "ABCDEFGHIJKLMNOP";
        encodeChannel(img, 0, c);
        QCOMPARE(decodeChannel(img, 0).name, QString("ABCDEFGHIJ"));
    }
    void bandFollowsFrequency() {
        QCOMPARE(bandForFrequency(2696500), 0);     // 26.965 MHz
        QCOMPARE(bandForFrequency(11852500), 1);
        QCOMPARE(bandForFrequency(14550000), 2);
        QCOMPARE(bandForFrequency(25535000), 3);
        QCOMPARE(bandForFrequency(36000000), 4);
        QCOMPARE(bandForFrequency(44600625), 5);
        QCOMPARE(bandForFrequency(86800000), 6);
        QCOMPARE(bandForFrequency(66), -1);
        QCOMPARE(bandForFrequency(140000000), -1);
    }
    void healthyChannelHasNoProblems() {
        const QByteArray img = fixture("f4hwn_v43.bin");
        QVERIFY(channelProblems(img, 0).isEmpty());
        QVERIFY(channelProblems(img, 16).isEmpty());          // empty slot
    }
    void damagedFrequencyIsReported() {
        const QByteArray img = fixture("damaged.bin");
        QVERIFY(!channelProblems(img, 3).isEmpty());          // holds 0.0257 MHz
        QVERIFY(!channelProblems(img, 24).isEmpty());         // holds 0.00066 MHz
        QVERIFY(channelProblems(img, 4).isEmpty());           // intact neighbour
    }
    void wrongBandMarkerIsReportedAndFixedByReencoding() {
        QByteArray img = fixture("f4hwn_v43.bin");
        const int cb = slotByName(img, "OLD BAND");            // carries another firmware's band marker
        QVERIFY(!channelProblems(img, cb).isEmpty());
        encodeChannel(img, cb, decodeChannel(img, cb));
        QVERIFY(channelProblems(img, cb).isEmpty());
    }
    void unknownModeIsReported() {
        QByteArray img = fixture("f4hwn_v43.bin");
        img[11] = char(0x30);
        QVERIFY(!channelProblems(img, 0).isEmpty());
    }
    void toneTextRoundTrips() {
        const QStringList all = allToneTexts();
        QCOMPARE(all.size(), 1 + 50 + 104 * 2);
        for (const QString &t : all) {
            int type = -1, code = -1;
            QVERIFY2(parseTone(t, type, code), qPrintable(t));
            QCOMPARE(toneText(type, code), t);
        }
        int type, code;
        QVERIFY(!parseTone("99.9", type, code));
    }

    void blankImageIsEmptyAndTakesChannels() {
        QByteArray img = blankImage();
        QCOMPARE(img.size(), MemSize);
        for (int i = 0; i < ChannelCount; ++i) {
            QVERIFY(decodeChannel(img, i).empty);
            QVERIFY(channelProblems(img, i).isEmpty());
        }
        QCOMPARE(freeSlotsFrom(img, 0), ChannelCount);
        // default settings, and nothing else: no password, no calibration
        QCOMPARE(settingValue(img, "squelch").toInt(), 1);
        QCOMPARE(settingValue(img, "logo1").toString(), QString("QUANSHENG"));
        QCOMPARE(settingValue(img, "logo2").toString(), QString("UV-K5"));
        QCOMPARE(findSetting(Model::V43, "int_flock")->options.at(settingValue(img, "int_flock").toInt()), QString("DEFAULT+ (137-174, 400-470)"));
        QCOMPARE(findSetting(Model::V43, "tot")->options.at(settingValue(img, "tot").toInt()), QString("1 min"));
        for (const char *id : {"sl1PriorCh1", "sl1PriorCh2", "sl2PriorCh1", "sl2PriorCh2", "sl3PriorCh1", "sl3PriorCh2"})
            QCOMPARE(settingValue(img, id).toInt(), 0);                  // no channels to point at
        int set = 0;
        for (const Setting &s : settings(Model::V43)) {
            const QVariant v = settingValue(img, s.id);
            QVERIFY2(v.isValid(), qPrintable(s.id));
            QByteArray again = img;
            if (s.kind != Setting::List || v.toInt() >= 0) set += setSettingValue(again, s.id, v) && again == img;     // stored as the program writes it
        }
        QVERIFY(set >= 70);
        QCOMPARE(img.mid(0x0e98, 8), QByteArray(8, '\xff'));
        QCOMPARE(img.mid(0x0c80, 0x0d60 - 0x0c80), QByteArray(0x0d60 - 0x0c80, '\xff'));     // VFOs
        QCOMPARE(img.mid(0x1c00, 0x1ff0 - 0x1c00), QByteArray(0x1ff0 - 0x1c00, '\xff'));     // DTMF contacts, calibration
        QVERIFY(planWrites(img, img).isEmpty());
        const ImportResult r = importPreset(img, *findPresetGroup("pmr446"), {});
        QVERIFY(r.ok);
        QCOMPARE(r.placed.first(), 0);
        QCOMPARE(decodeChannel(img, 15).name, QString("PMR 16"));
        QVERIFY(channelProblems(img, 15).isEmpty());
    }

    // ---- preset channel lists
    void presetGroupsAreWellFormed() {
        QStringList ids;
        for (const PresetGroup &g : presetGroups()) {
            QVERIFY2(!ids.contains(g.id), qPrintable(g.id));
            ids << g.id;
            QVERIFY2(!g.channels.isEmpty() && g.channels.size() <= ChannelCount, qPrintable(g.id));
            QVERIFY2(!g.name.isEmpty() && !g.note.isEmpty(), qPrintable(g.id));
            QByteArray img(MemSize, '\xff');
            QStringList names;
            QList<QPair<quint32, int>> seen;
            for (int i = 0; i < g.channels.size(); ++i) {
                const Channel &c = g.channels.at(i);
                encodeChannel(img, i, c);
                QVERIFY2(decodeChannel(img, i) == c, qPrintable(c.name));   // name fits, values storable
                QVERIFY2(channelProblems(img, i).isEmpty(), qPrintable(c.name));
                QVERIFY2(bandForFrequency(txFrequency(c)) >= 0, qPrintable(c.name));
                QVERIFY2(!c.name.isEmpty() && !names.contains(c.name), qPrintable(c.name));
                names << c.name;
                // repeaters of a region and satellite Doppler steps share frequencies; elsewhere a repeat is a mistake
                QVERIFY2(g.id.startsWith("rpt_it_") || g.id == "satellites" || !seen.contains({c.freq, c.modulation}), qPrintable(c.name));
                seen.append({c.freq, c.modulation});
            }
        }
        for (const char *id : {"cb_fm", "cb_am", "marine", "pmr446", "lpd433", "freenet"}) QVERIFY2(findPresetGroup(id), id);
        QVERIFY(!findPresetGroup("nope"));
    }
    void presetFrequencies() {
        auto ch = [](const char *group, const QString &name) {
            for (const Channel &c : findPresetGroup(group)->channels)
                if (c.name == name) return c;
            qFatal("no channel %s", qPrintable(name));
            return Channel{};
        };
        auto rx = [&](const char *g, const char *n) { return ch(g, n).freq; };
        auto tx = [&](const char *g, const char *n) { return txFrequency(ch(g, n)); };
        QCOMPARE(findPresetGroup("cb_fm")->channels.size(), 40);
        QCOMPARE(rx("cb_fm", "CB 01 FM"), 2696500u);
        QCOMPARE(rx("cb_fm", "CB 09 FM"), 2706500u);
        QCOMPARE(rx("cb_fm", "CB 19 FM"), 2718500u);
        QCOMPARE(rx("cb_fm", "CB 23 FM"), 2725500u);
        QCOMPARE(rx("cb_fm", "CB 24 FM"), 2723500u);
        QCOMPARE(rx("cb_fm", "CB 40 FM"), 2740500u);
        QCOMPARE(modulationNames().at(ch("cb_am", "CB 09 AM").modulation), QString("AM"));
        QCOMPARE(rx("cb_am", "CB 09 AM"), 2706500u);

        QCOMPARE(findPresetGroup("marine")->channels.size(), 56);          // 1-28 and 60-88 without 70
        QCOMPARE(rx("marine", "Marine 16"), 15680000u);
        QCOMPARE(tx("marine", "Marine 16"), 15680000u);
        QCOMPARE(ch("marine", "Marine 16").shift, 0);
        QCOMPARE(rx("marine", "Marine 01"), 16065000u);                    // ship side: listens to the coast station
        QCOMPARE(tx("marine", "Marine 01"), 15605000u);
        QCOMPARE(ch("marine", "Marine 01").shift, 2);
        QCOMPARE(ch("marine", "Marine 01").offset, 460000u);
        QCOMPARE(tx("marine", "Marine 28"), 15740000u);
        QCOMPARE(rx("marine", "Marine 28"), 16200000u);
        QCOMPARE(rx("marine", "Marine 88"), 15742500u);
        for (const Channel &c : findPresetGroup("marine")->channels) QVERIFY(c.name != "Marine 70");
        QCOMPARE(powerNames().at(ch("marine", "Marine 75").power), QString("LOW5"));

        QCOMPARE(findPresetGroup("pmr446")->channels.size(), 16);
        QCOMPARE(rx("pmr446", "PMR 01"), 44600625u);
        QCOMPARE(rx("pmr446", "PMR 16"), 44619375u);
        QCOMPARE(ch("pmr446", "PMR 01").narrow, true);
        QCOMPARE(powerNames().at(ch("pmr446", "PMR 01").power), QString("LOW4"));     // 0.5 W
        QCOMPARE(findPresetGroup("lpd433")->channels.size(), 69);
        QCOMPARE(rx("lpd433", "LPD 01"), 43307500u);
        QCOMPARE(rx("lpd433", "LPD 69"), 43477500u);
        QCOMPARE(powerNames().at(ch("lpd433", "LPD 01").power), QString("LOW1"));     // the lowest the radio has
        QCOMPARE(findPresetGroup("freenet")->channels.size(), 6);
        QCOMPARE(rx("freenet", "Freenet 1"), 14902500u);
        QCOMPARE(rx("freenet", "Freenet 6"), 14911250u);
        QCOMPARE(rx("cb43", "43MHz 01"), 4330000u);
        QCOMPARE(rx("frs_gmrs", "FRS 01"), 46256250u);
        QCOMPARE(rx("noaa", "NOAA WX1"), 16255000u);
        QCOMPARE(rx("ham", "2m FM"), 14550000u);
        QCOMPARE(modulationNames().at(ch("ham", "2m SSB").modulation), QString("USB"));
    }
    void shippedListFilesAreClean() {
        QVERIFY2(presetProblems().isEmpty(), qPrintable(presetProblems().join("\n")));
        QVERIFY(presetGroups().size() >= 30);
        QCOMPARE(presetGroups().first().id, QString("cb_fm"));          // the number prefix sets the order
        for (const PresetGroup &g : presetGroups()) {                    // every list survives being written and read back
            const PresetFile again = parsePresetCsv(presetCsv(g).toUtf8(), g.id);
            QVERIFY2(again.problems.isEmpty(), qPrintable(g.id));
            QCOMPARE(again.group.name, g.name);
            QCOMPARE(again.group.note, g.note);
            QVERIFY2(again.group.channels == g.channels, qPrintable(g.id));
        }
        const PresetGroup *sat = findPresetGroup("satellites");
        QVERIFY(sat);
        for (const Channel &c : sat->channels) {                         // amateur satellite segments only
            for (quint32 f : {c.freq, txFrequency(c)})
                QVERIFY2((f >= 14580000 && f <= 14600000) || (f >= 43500000 && f <= 43800000), qPrintable(c.name));
        }
    }
    void listFileFormat() {
        QCOMPARE(presetIdFromFileName("04-pmr446.csv"), QString("pmr446"));
        QCOMPARE(presetIdFromFileName("/x/My List.CSV"), QString("my list"));
        const PresetFile f = parsePresetCsv(
            "# name: Mine\n# note: my own\n# anything else is a comment\n\n"
            "Name;RX;TX;tx_tone;width;extra\n"
            "Home;145,500;;;narrow;x\n"
            "\"Rpt; nord\";145.6;145.0;88.5;;\n"
            "DCS one;433.5;;D023N;;\n"
            "Up;430.1;435.1;;;\n", "mine");
        QVERIFY2(f.problems.isEmpty(), qPrintable(f.problems.join("\n")));
        QCOMPARE(f.group.id, QString("mine"));
        QCOMPARE(f.group.name, QString("Mine"));
        QCOMPARE(f.group.note, QString("my own"));
        QCOMPARE(f.group.channels.size(), 4);
        const Channel a = f.group.channels.at(0), b = f.group.channels.at(1), up = f.group.channels.at(3);
        QCOMPARE(a.name, QString("Home"));
        QCOMPARE(a.freq, 14550000u);
        QCOMPARE(a.shift, 0);
        QCOMPARE(a.offset, 0u);
        QCOMPARE(a.narrow, true);
        QCOMPARE(modulationNames().at(a.modulation), QString("FM"));     // defaults
        QCOMPARE(powerNames().at(a.power), QString("LOW5"));
        QCOMPARE(stepsKHz().at(a.step), 12.5);
        QCOMPARE(a.scanLists, 0);
        QCOMPARE(b.name, QString("Rpt; nord"));
        QCOMPARE(b.shift, 2);
        QCOMPARE(b.offset, 60000u);
        QCOMPARE(txFrequency(b), 14500000u);
        QCOMPARE(toneText(b.txToneType, b.txToneCode), QString("88.5"));
        QCOMPARE(b.rxToneType, 0);
        QCOMPARE(b.narrow, false);
        QCOMPARE(toneText(f.group.channels.at(2).txToneType, f.group.channels.at(2).txToneCode), QString("D023N"));
        QCOMPARE(up.shift, 1);
        QCOMPARE(up.offset, 500000u);
        QCOMPARE(txFrequency(up), 43510000u);
    }
    void listsFromTheOtherProgramCanBeUsed() {
        // rt860cps writes SSB, Low and High
        const PresetFile f = parsePresetCsv("name,rx,mode,power\nA,144.3,SSB,High\nB,446.00625,fm,Low\nC,145.5,AM,low3\nD,145.5,,Mid\n", "x");
        QVERIFY2(f.problems.isEmpty(), qPrintable(f.problems.join("\n")));
        QCOMPARE(modulationNames().at(f.group.channels.at(0).modulation), QString("USB"));
        QCOMPARE(powerNames().at(f.group.channels.at(0).power), QString("HIGH"));
        QCOMPARE(powerNames().at(f.group.channels.at(1).power), QString("LOW5"));
        QCOMPARE(powerNames().at(f.group.channels.at(2).power), QString("LOW3"));
        QCOMPARE(powerNames().at(f.group.channels.at(3).power), QString("MID"));
    }
    void listFileProblemsAreReported() {
        const PresetFile f = parsePresetCsv(
            "name,rx,tx,tx_tone,mode\n"
            "Good,446.00625,,,\n"
            "Bad freq,abc,,,\n"
            "Too low,5.0,,,\n"
            "Bad tx,145.5,zzz,,\n"
            "Bad tone,145.5,,xyz,\n"
            "Bad mode,145.5,,,CW\n"
            "A name that is too long,145.5,,,\n"
            "Caff\xc3\xa8,145.5,,,\n", "x");
        QCOMPARE(f.group.channels.size(), 2);
        QCOMPARE(f.group.name, QString("x"));                            // no "# name:" line: the file name
        QCOMPARE(f.group.channels.at(1).name, QString("A name tha"));
        QCOMPARE(f.problems.size(), 7);
        QVERIFY(f.problems.at(0).startsWith("line 3:"));
        QVERIFY(f.problems.at(4).contains("FM, AM, USB"));
        QVERIFY(f.problems.at(5).contains("stored as"));
        QVERIFY(f.problems.at(6).startsWith("line 9:"));                 // only plain ASCII fits in a name
        QCOMPARE(parsePresetCsv("145.5,Home\n", "x").group.channels.size(), 0);     // no header row
        QVERIFY(!parsePresetCsv("145.5,Home\n", "x").problems.isEmpty());
        QVERIFY(!parsePresetCsv("", "x").problems.isEmpty());
    }
    void userListsAddAndReplace() {
        QTemporaryDir dir;
        auto write = [&](const char *name, const char *text) {
            QFile f(dir.filePath(name));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(text);
        };
        write("pmr446.csv", "# name: My PMR\nname,rx\nOnly one,446.00625\n");
        write("99-club.csv", "# name: Club\nname,rx,tx\nClub rpt,145.6,145.0\nBroken,nope,\n");
        write("notes.txt", "not a list");
        const int before = int(presetGroups().size());
        int pmrAt = -1;
        for (int i = 0; i < before; ++i)
            if (presetGroups().at(i).id == "pmr446") pmrAt = i;
        QVERIFY(pmrAt >= 0);
        setPresetDirs({QStringLiteral(K5_LISTS_SOURCE_DIR), dir.path(), dir.filePath("missing")});
        QCOMPARE(presetGroups().size(), before + 1);
        QCOMPARE(findPresetGroup("pmr446")->name, QString("My PMR"));   // replaced, same place in the order
        QCOMPARE(findPresetGroup("pmr446")->channels.size(), 1);
        QCOMPARE(presetGroups().at(pmrAt).id, QString("pmr446"));
        QCOMPARE(presetGroups().last().id, QString("club"));
        QCOMPARE(presetGroups().last().channels.size(), 1);
        QCOMPARE(presetProblems().size(), 1);
        QVERIFY(presetProblems().first().startsWith("99-club.csv: line 4:"));
        setPresetDirs({QStringLiteral(K5_LISTS_SOURCE_DIR)});
        QCOMPARE(presetGroups().size(), before);
        QCOMPARE(findPresetGroup("pmr446")->channels.size(), 16);
    }
    void italianAirportsAndRepeaters() {
        int total = 0;
        for (const char *id : {"air_it_north", "air_it_centre", "air_it_south"}) {
            const PresetGroup *g = findPresetGroup(id);
            QVERIFY2(g, id);
            QVERIFY(presetUsesAirband(*g));
            total += int(g->channels.size());
            for (const Channel &c : g->channels) {
                QCOMPARE(modulationNames().at(c.modulation), QString("AM"));
                QVERIFY2(c.freq >= 11800000 && c.freq <= 13697500, qPrintable(c.name));
                QVERIFY2(c.name.startsWith("LI"), qPrintable(c.name));
            }
        }
        QVERIFY(total > 100);
        QVERIFY(!presetUsesAirband(*findPresetGroup("pmr446")));
        QVERIFY(presetUsesAirband(*findPresetGroup("distress")));

        int lists = 0;
        total = 0;
        for (const PresetGroup &g : presetGroups()) {
            if (!g.id.startsWith("rpt_it_")) continue;
            ++lists;
            total += int(g.channels.size());
            for (const Channel &c : g.channels) {
                const quint32 tx = txFrequency(c);
                const bool vhf = c.freq >= 14400000 && c.freq <= 14600000, uhf = c.freq >= 43000000 && c.freq <= 44000000;
                QVERIFY2(vhf || uhf, qPrintable(c.name));
                QVERIFY2(c.shift != 0, qPrintable(c.name));
                // the input stays inside the same amateur band
                QVERIFY2(vhf ? tx >= 14400000 && tx <= 14600000 : tx >= 43000000 && tx <= 44000000, qPrintable(c.name));
                QCOMPARE(modulationNames().at(c.modulation), QString("FM"));
                QCOMPARE(c.rxToneType, 0);
            }
        }
        QVERIFY(lists >= 15);
        QVERIFY(total > 300);
        QVERIFY(findPresetGroup("rpt_it_lazio"));
    }
    void importFillsEmptySlotsInOrder() {
        QByteArray img = fixture("f4hwn_v43.bin");                       // slots 1 to 10 in use
        const QByteArray before = img;
        const PresetGroup &g = *findPresetGroup("freenet");
        const ImportResult r = importPreset(img, g, {});
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.placed, (QList<int>{10, 11, 12, 13, 14, 15}));
        for (int i = 0; i < 10; ++i) QCOMPARE(decodeChannel(img, i), decodeChannel(before, i));     // existing channels untouched
        QCOMPARE(decodeChannel(img, 10).name, QString("Freenet 1"));
        QCOMPARE(decodeChannel(img, 15).name, QString("Freenet 6"));
        QCOMPARE(decodeChannel(img, 10).scanLists, 0);
        QVERIFY(channelProblems(img, 10).isEmpty());
        QVERIFY(decodeChannel(img, 16).empty);
        // only channel memory, attributes and names change
        QCOMPARE(img.mid(0x0e70, 0x0d60 - 0x0e70 + 0x1f0), before.mid(0x0e70, 0x0d60 - 0x0e70 + 0x1f0));
        QCOMPARE(img.mid(0x1d00), before.mid(0x1d00));
        // a start slot in the middle skips used slots, and the channels can go into a scan list
        ImportOptions o;
        o.firstSlot = 13;
        o.scanList = 3;
        const ImportResult r2 = importPreset(img, g, o);
        QVERIFY(r2.ok);
        QCOMPARE(r2.placed, (QList<int>{16, 17, 18, 19, 20, 21}));
        QCOMPARE(decodeChannel(img, 16).scanLists, 4);
        QCOMPARE(decodeChannel(img, 10).scanLists, 0);
    }
    void importLocksTransmitOnTheAirBand() {
        const PresetGroup &g = *findPresetGroup("distress");            // two air band and two marine channels
        QByteArray img = fixture("f4hwn_v43.bin");
        ImportResult r = importPreset(img, g, {});
        QVERIFY(r.ok);
        int locked = 0;
        for (int s : r.placed) {
            const Channel c = decodeChannel(img, s);
            QCOMPARE(c.txLock, isAirband(c));
            locked += c.txLock;
        }
        QCOMPARE(locked, 2);
        img = fixture("f4hwn_v43.bin");
        ImportOptions o;
        o.lockAirband = false;
        r = importPreset(img, g, o);
        for (int s : r.placed) QVERIFY(!decodeChannel(img, s).txLock);
    }
    void importIsAllOrNothing() {
        QByteArray img = fixture("f4hwn_v43.bin");
        const QByteArray before = img;
        QCOMPARE(freeSlotsFrom(img, 0), 190);
        QCOMPARE(freeSlotsFrom(img, 180), 20);
        ImportOptions o;
        o.firstSlot = 180;
        const ImportResult r = importPreset(img, *findPresetGroup("cb_fm"), o);
        QVERIFY(!r.ok);
        QVERIFY(r.error.contains("40"));
        QCOMPARE(img, before);
        o.firstSlot = 500;
        QVERIFY(!importPreset(img, *findPresetGroup("cb_fm"), o).ok);
        QByteArray small = img.left(100);
        QVERIFY(!importPreset(small, *findPresetGroup("freenet"), {}).ok);
        QCOMPARE(img, before);
    }

    // ---- settings
    void readsSettingsFromImage() {
        const QByteArray img = fixture("f4hwn_v43.bin");
        QCOMPARE(settingValue(img, "squelch").toInt(), 1);
        QCOMPARE(findSetting(Model::V43, "mic_gain")->options.at(settingValue(img, "mic_gain").toInt()), QString("+12.0dB"));
        QCOMPARE(settingValue(img, "backlight_min").toInt(), 0);
        QCOMPARE(settingValue(img, "backlight_max").toInt(), 10);
        QCOMPARE(settingValue(img, "logo1").toString(), QString("K5 EDITOR"));
        QCOMPARE(findSetting(Model::V43, "int_flock")->options.at(settingValue(img, "int_flock").toInt()), QString("UNLOCK ALL"));
        QCOMPARE(findSetting(Model::V43, "set_pwr")->options.at(settingValue(img, "set_pwr").toInt()), QString("< 20mW"));
        QCOMPARE(findSetting(Model::V43, "tot")->options.at(settingValue(img, "tot").toInt()), QString("1 min"));
        QCOMPARE(findSetting(Model::V43, "battery_save")->options.at(settingValue(img, "battery_save").toInt()), QString("1:4"));
        QCOMPARE(settingValue(img, "s0_level").toInt(), -130);
        QCOMPARE(settingValue(img, "button_beep").toBool(), false);
        QCOMPARE(settingValue(img, "mic_bar").toBool(), true);
        QCOMPARE(settingValue(img, "sl1PriorCh1").toInt(), 0);     // "None"
    }
    void everySettingReadsWithoutCrashingAndHasGroup() {
        const QByteArray img = fixture("f4hwn_v43.bin");
        QVERIFY(settings(Model::V43).size() > 40);
        for (const Setting &s : settings(Model::V43)) {
            QVERIFY2(!s.group.isEmpty() && !s.label.isEmpty(), qPrintable(s.id));
            QVERIFY2(settingValue(img, s.id).isValid(), qPrintable(s.id));
        }
    }
    void writingASettingBackKeepsItsValue() {
        const QByteArray img = fixture("f4hwn_v43.bin");
        int checked = 0;
        for (const Setting &s : settings(Model::V43)) {
            const QVariant v = settingValue(img, s.id);
            if (s.kind == Setting::List && v.toInt() < 0) continue;                         // stored value not in list
            if (s.kind == Setting::Int && (v.toInt() < s.min || v.toInt() > s.max)) continue; // stored value out of range
            QByteArray out = img;
            QVERIFY2(setSettingValue(out, s.id, v), qPrintable(s.id));
            QVERIFY2(settingValue(out, s.id) == v, qPrintable(s.id));
            ++checked;
        }
        QVERIFY(checked > 40);
    }
    void writesPlainByteSetting() {
        const QByteArray img = fixture("f4hwn_v43.bin");
        QByteArray out = img;
        QVERIFY(setSettingValue(out, "squelch", 5));
        QCOMPARE(quint8(out[0xe71]), quint8(5));
        out[0xe71] = img[0xe71];
        QCOMPARE(out, img);
    }
    void writesBitFieldWithoutTouchingNeighbours() {
        QByteArray out = fixture("f4hwn_v43.bin");
        QCOMPARE(quint8(out[0xe78]), quint8(0x0a));
        QVERIFY(setSettingValue(out, "backlight_min", 3));
        QCOMPARE(quint8(out[0xe78]), quint8(0x3a));
        QVERIFY(setSettingValue(out, "set_pwr", 4));
        QCOMPARE(quint8(out[0x1ff7]), quint8(0x40));
        QVERIFY(setSettingValue(out, "mic_bar", false));
        QCOMPARE(quint8(out[0xf47]), quint8(0x23));
    }
    void writesTextWithFirmwarePadding() {
        QByteArray out = fixture("f4hwn_v43.bin");
        QVERIFY(setSettingValue(out, "logo1", "HELLO"));
        QCOMPARE(out.mid(0xeb0, 16), QByteArray("HELLO") + QByteArray(8, '\0') + hex("ffffff"));
        QVERIFY(!setSettingValue(out, "logo1", "THIS IS TOO LONG"));
        QVERIFY(setSettingValue(out, "dtmf_dtmf_up_code", "12AB"));
        QCOMPARE(out.mid(0xef8, 16), QByteArray("12AB") + QByteArray(12, '\0'));
        QVERIFY(!setSettingValue(out, "dtmf_dtmf_up_code", "12xz"));
    }
    void rejectsOutOfRangeValues() {
        QByteArray out = fixture("f4hwn_v43.bin");
        QVERIFY(setSettingValue(out, "squelch", 9));
        const QByteArray before = out;
        QVERIFY(!setSettingValue(out, "squelch", 10));
        QVERIFY(!setSettingValue(out, "mic_gain", 99));
        QVERIFY(!setSettingValue(out, "no_such_setting", 1));
        QCOMPARE(out, before);
    }
    void voxCombinesSwitchAndLevel() {
        QByteArray out = fixture("f4hwn_v43.bin");
        QVERIFY(setSettingValue(out, "vox", 3));
        QCOMPARE(quint8(out[0xe75]), quint8(1));
        QCOMPARE(quint8(out[0xe76]), quint8(2));
        QCOMPARE(settingValue(out, "vox").toInt(), 3);
        QVERIFY(setSettingValue(out, "vox", 0));
        QCOMPARE(quint8(out[0xe75]), quint8(0));
        QCOMPARE(settingValue(out, "vox").toInt(), 0);
    }
    void rxModeDependsOnMainVfo() {
        QByteArray out = fixture("f4hwn_v43.bin");
        QCOMPARE(quint8(out[0xeab]), quint8(1));                  // main VFO is B in the fixture
        QVERIFY(setSettingValue(out, "rx_mode", 3));              // MAIN TX DUAL RX
        QCOMPARE(quint8(out[0xe7a]), quint8(2));
        QCOMPARE(quint8(out[0xe7c]), quint8(2));
        QCOMPARE(settingValue(out, "rx_mode").toInt(), 3);
        QVERIFY(setSettingValue(out, "rx_mode", 1));              // DUAL RX RESPOND
        QCOMPARE(quint8(out[0xe7a]), quint8(0));
        QCOMPARE(quint8(out[0xe7c]), quint8(2));
    }
    void priorityChannelUsesFFForNone() {
        QByteArray out = fixture("f4hwn_v43.bin");
        QVERIFY(setSettingValue(out, "sl1PriorCh1", 5));          // "Channel M5"
        QCOMPARE(quint8(out[0xf1a]), quint8(4));
        QVERIFY(setSettingValue(out, "sl1PriorCh1", 0));
        QCOMPARE(quint8(out[0xf1a]), quint8(0xff));
    }
    void scaledAndNegatedIntegers() {
        QByteArray out = fixture("f4hwn_v43.bin");
        QVERIFY(setSettingValue(out, "dtmf_preload_time", 500));
        QCOMPARE(quint8(out[0xed5]), quint8(50));
        QVERIFY(setSettingValue(out, "s9_level", -80));
        QCOMPARE(quint8(out[0xea2]), quint8(80));
    }
    void byteTheRadioNeverWroteReadsAsNotSet() {
        const QByteArray img = fixture("f4hwn_v43.bin");
        QCOMPARE(quint8(img[0x1ff5]), quint8(0xff));               // never saved by the radio
        QCOMPARE(settingValue(img, "set_inv").toInt(), -1);
        QCOMPARE(settingValue(img, "set_met").toInt(), -1);
        QVERIFY(settingValue(img, "set_contrast").toInt() < 0);
    }
    void firstWriteIntoUnsetByteStartsFromFirmwareDefaults() {
        QByteArray out = fixture("f4hwn_v43.bin");
        QVERIFY(setSettingValue(out, "set_met", 1));
        QCOMPARE(quint8(out[0x1ff5]), quint8(0x4b));               // S-meter classic, contrast 11, rest off
        QCOMPARE(settingValue(out, "set_inv").toInt(), 0);
        QCOMPARE(settingValue(out, "set_contrast").toInt(), 11);
    }
    void unlockAllCannotBeEnabledFromHere() {
        QByteArray out = fixture("f4hwn_v43.bin");
        QVERIFY(setSettingValue(out, "int_flock", 10));            // already unlocked: fine
        QVERIFY(setSettingValue(out, "int_flock", 0));
        QVERIFY(!setSettingValue(out, "int_flock", 10));           // must be done in the radio menu
        QCOMPARE(quint8(out[0xf40]), quint8(0));
    }

    // ---- write planning
    void planCoversChangedBytesInEightByteBlocks() {
        const QByteArray base = fixture("f4hwn_v43.bin");
        QByteArray work = base;
        work[0x0013] = char(work[0x0013] ^ 1);
        const auto plan = planWrites(base, work);
        QCOMPARE(plan.size(), 1);
        QCOMPARE(plan[0].offset, 0x0010);
        QCOMPARE(plan[0].data, work.mid(0x0010, 8));
    }
    void planMergesAdjacentBlocksUpToPacketLimit() {
        const QByteArray base = fixture("f4hwn_v43.bin");
        QByteArray work = base;
        for (int i = 0x100; i < 0x100 + 0x90; ++i) work[i] = char(work[i] ^ 1);
        const auto plan = planWrites(base, work);
        QCOMPARE(plan.size(), 2);
        QCOMPARE(plan[0].offset, 0x100);
        QCOMPARE(plan[0].data.size(), 0x80);
        QCOMPARE(plan[1].offset, 0x180);
        QCOMPARE(plan[1].data.size(), 0x10);
    }
    void planNeverTouchesCalibration() {
        const QByteArray base = fixture("f4hwn_v43.bin");
        QByteArray work = base;
        for (int off : {0x1d00, 0x1e00, 0x1f40, 0x1f8e, 0x1ff0, 0x1ffa}) work[off] = char(work[off] ^ 1);
        QVERIFY(planWrites(base, work).isEmpty());
        work[0x1cff] = char(work[0x1cff] ^ 1);                 // last writable byte
        QCOMPARE(planWrites(base, work).size(), 1);
    }
    void planWritesExtraSettingsAsOneFixedBlock() {
        const QByteArray base = fixture("f4hwn_v43.bin");
        QByteArray work = base;
        work[0x1ff7] = 0x40;
        const auto plan = planWrites(base, work);
        QCOMPARE(plan.size(), 1);
        QCOMPARE(plan[0].offset, 0x1ff2);
        QCOMPARE(plan[0].data, work.mid(0x1ff2, 8));
    }

    // ---- radio
    void readsFirmwareAndWholeMemory() {
        FakeRadio fake; fake.eeprom = fixture("f4hwn_v43.bin");
        Radio radio(fake);
        QCOMPARE(radio.hello(), QString("F4HWN v4.3"));
        QCOMPARE(radio.readAll(MemSize), fake.eeprom);
        QVERIFY(fake.writes.isEmpty());
    }
    void helloSurvivesBootNoiseAndOneLostCommand() {
        FakeRadio fake; fake.eeprom = fixture("f4hwn_v43.bin");
        fake.ignoreCommands = 1;
        fake.noiseBeforeNextReply = hex("aa550200");
        Radio radio(fake, 30);
        QCOMPARE(radio.hello(), QString("F4HWN v4.3"));
    }
    void silentRadioRaisesError() {
        FakeRadio fake; fake.eeprom = fixture("f4hwn_v43.bin");
        fake.ignoreCommands = 100;
        Radio radio(fake, 30);
        QVERIFY_EXCEPTION_THROWN(radio.hello(), RadioError);
    }

    // ---- writing to the radio
    void writeSendsOnlyChangedBlocksAndResets() {
        FakeRadio fake; fake.eeprom = fixture("f4hwn_v43.bin");
        const QByteArray base = fake.eeprom;
        QByteArray work = base;
        Channel c = decodeChannel(work, 0); c.name = "RENAMED"; encodeChannel(work, 0, c);
        QTemporaryDir dir; Radio radio(fake);
        const WriteResult r = writeToRadio(radio, base, work, {dir.path(), false, {}});
        QCOMPARE(r.status, WriteResult::Ok);
        QCOMPARE(fake.eeprom, work);
        QCOMPARE(r.radioImage, work);
        QCOMPARE(fake.writes.size(), 1);
        QCOMPARE(fake.writes[0].first, 0xf50);
        QVERIFY(fake.wasReset);
    }
    void writeSavesBackupOfRadioBeforeChangingIt() {
        FakeRadio fake; fake.eeprom = fixture("f4hwn_v43.bin");
        const QByteArray base = fake.eeprom;
        QByteArray work = base; setSettingValue(work, "squelch", 4);
        QTemporaryDir dir; Radio radio(fake);
        const WriteResult r = writeToRadio(radio, base, work, {dir.path(), false, {}});
        QCOMPARE(r.status, WriteResult::Ok);
        QFile f(r.backupPath);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), base);
        QVERIFY(r.backupPath.startsWith(dir.path()));
    }
    void writeRefusesUnknownFirmware() {
        FakeRadio fake; fake.eeprom = fixture("f4hwn_v43.bin"); fake.firmware = "OTHER 1.0";
        const QByteArray base = fake.eeprom;
        QByteArray work = base; setSettingValue(work, "squelch", 4);
        QTemporaryDir dir; Radio radio(fake);
        const WriteResult r = writeToRadio(radio, base, work, {dir.path(), false, {}});
        QCOMPARE(r.status, WriteResult::UnsupportedFirmware);
        QVERIFY(fake.writes.isEmpty());
        QCOMPARE(fake.eeprom, base);
    }
    void writeWithNoChangesDoesNothing() {
        FakeRadio fake; fake.eeprom = fixture("f4hwn_v43.bin");
        QTemporaryDir dir; Radio radio(fake);
        const WriteResult r = writeToRadio(radio, fake.eeprom, fake.eeprom, {dir.path(), false, {}});
        QCOMPARE(r.status, WriteResult::NothingToWrite);
        QVERIFY(fake.writes.isEmpty());
        QVERIFY(!fake.wasReset);
    }
    void writeStopsWhenRadioChangedTheSameBlock() {
        FakeRadio fake; fake.eeprom = fixture("f4hwn_v43.bin");
        const QByteArray base = fake.eeprom;
        QByteArray work = base; setSettingValue(work, "squelch", 4);       // 0xe71
        fake.eeprom[0xe72] = 0x20;                                          // radio changed its timeout
        QTemporaryDir dir; Radio radio(fake);
        const WriteResult r = writeToRadio(radio, base, work, {dir.path(), false, {}});
        QCOMPARE(r.status, WriteResult::Conflict);
        QCOMPARE(r.conflictOffsets, QList<int>{0xe70});
        QVERIFY(fake.writes.isEmpty());
    }
    void writeKeepsRadioChangesInOtherBlocks() {
        FakeRadio fake; fake.eeprom = fixture("f4hwn_v43.bin");
        const QByteArray base = fake.eeprom;
        QByteArray work = base; setSettingValue(work, "squelch", 4);
        fake.eeprom[0xc90] = 0x55;                                          // radio saved VFO state
        QTemporaryDir dir; Radio radio(fake);
        const WriteResult r = writeToRadio(radio, base, work, {dir.path(), false, {}});
        QCOMPARE(r.status, WriteResult::Ok);
        QCOMPARE(quint8(fake.eeprom[0xc90]), quint8(0x55));
        QCOMPARE(quint8(fake.eeprom[0xe71]), quint8(4));
        QCOMPARE(r.radioImage, fake.eeprom);
    }
    void writeCanOverwriteConflictWhenAsked() {
        FakeRadio fake; fake.eeprom = fixture("f4hwn_v43.bin");
        const QByteArray base = fake.eeprom;
        QByteArray work = base; setSettingValue(work, "squelch", 4);
        fake.eeprom[0xe72] = 0x20;
        QTemporaryDir dir; Radio radio(fake);
        const WriteResult r = writeToRadio(radio, base, work, {dir.path(), true, {}});
        QCOMPARE(r.status, WriteResult::Ok);
        QCOMPARE(fake.eeprom.mid(0xe70, 8), work.mid(0xe70, 8));
    }
    void writeNeverSendsCalibrationEvenIfImageDiffers() {
        FakeRadio fake; fake.eeprom = fixture("f4hwn_v43.bin");
        const QByteArray base = fake.eeprom;
        QByteArray work = base; work[0x1e00] = 0x11; setSettingValue(work, "squelch", 4);
        QTemporaryDir dir; Radio radio(fake);
        const WriteResult r = writeToRadio(radio, base, work, {dir.path(), false, {}});
        QCOMPARE(r.status, WriteResult::Ok);
        QCOMPARE(fake.eeprom[0x1e00], base[0x1e00]);
        for (const auto &w : fake.writes) QVERIFY(w.first + w.second <= 0x1d00 || w.first == 0x1ff2);
    }
    void writeReportsVerifyFailure() {
        FakeRadio fake; fake.eeprom = fixture("f4hwn_v43.bin");
        const QByteArray base = fake.eeprom;
        QByteArray work = base; setSettingValue(work, "squelch", 4);
        // a radio that acknowledges writes but does not keep them
        struct Forgetful : k5::Transport {
            FakeRadio &radio; QByteArray keep;
            explicit Forgetful(FakeRadio &r) : radio(r), keep(r.eeprom) {}
            void write(const QByteArray &b) override { radio.write(b); radio.eeprom = keep; }
            QByteArray read(int t) override { return radio.read(t); }
            void discardInput() override { radio.discardInput(); }
        } forgetful(fake);
        QTemporaryDir dir; Radio radio(forgetful);
        const WriteResult r = writeToRadio(radio, base, work, {dir.path(), false, {}});
        QCOMPARE(r.status, WriteResult::VerifyFailed);
        QCOMPARE(fake.writes.size(), 1);
        QVERIFY(!fake.wasReset);
    }

    // ---- F4HWN Fusion v7.0: the other memory layout
    void firmwaresAndImagesAreToldApart() {
        QCOMPARE(modelForFirmware("F4HWN v4.3"), Model::V43);
        QCOMPARE(modelForFirmware("F4HWN v7.0.0"), Model::Fusion7);
        QCOMPARE(modelForFirmware("F4HWN v7.1.0"), Model::None);          // a later layout is not assumed to be the same
        QCOMPARE(modelForFirmware("F4HWN v5.4.0"), Model::None);
        QCOMPARE(modelForFirmware("7.00.16"), Model::None);               // stock
        QVERIFY(!firmwareSupported("7.00.16"));
        QCOMPARE(modelOf(fixture("f4hwn_v43.bin")), Model::V43);
        QCOMPARE(modelOf(fixture("fusion_v7.bin")), Model::Fusion7);
        QCOMPARE(modelOf(QByteArray(1000, '\xff')), Model::None);
        QCOMPARE(memSize(Model::Fusion7), 0xB190);
        QCOMPARE(channelCount(Model::Fusion7), 1024);
        QCOMPARE(readSizeForFirmware("F4HWN v7.0.0"), 0xB190);
        QCOMPARE(readSizeForFirmware("7.00.16"), 0x2000);
        // a setting of one firmware is not offered, read or written on the other
        QVERIFY(findSetting(Model::Fusion7, "set_fnt") && !findSetting(Model::V43, "set_fnt"));
        QVERIFY(findSetting(Model::V43, "sl1PriorCh1") && !findSetting(Model::Fusion7, "sl1PriorCh1"));
        QByteArray v43 = fixture("f4hwn_v43.bin");
        QVERIFY(!settingValue(v43, "set_fnt").isValid());
        QVERIFY(!setSettingValue(v43, "set_fnt", 1));
        QCOMPARE(v43, fixture("f4hwn_v43.bin"));
    }
    void fusionDecodesChannels() {
        const QByteArray img = fixture("fusion_v7.bin");
        const Channel one = decodeChannel(img, 0);
        QCOMPARE(one.name, QString("FUSION ONE"));
        QCOMPARE(one.freq, 44600625u);
        QCOMPARE(one.scanList, 1);
        QCOMPARE(one.scanLists, 0);
        const Channel rpt = decodeChannel(img, 1);
        QCOMPARE(rpt.shift, 2);
        QCOMPARE(rpt.offset, 60000u);
        QCOMPARE(toneText(rpt.txToneType, rpt.txToneCode), QString("88.5"));
        QCOMPARE(powerNames().at(rpt.power), QString("HIGH"));
        QCOMPARE(rpt.scanList, 2);
        QCOMPARE(decodeChannel(img, 2).scanList, ScanListAll);
        const Channel air = decodeChannel(img, 3);
        QCOMPARE(modulationNames().at(air.modulation), QString("AM"));
        QVERIFY(air.narrow);
        const Channel far = decodeChannel(img, 599);
        QCOMPARE(far.name, QString("FAR SLOT"));
        QCOMPARE(far.scanList, 24);
        QCOMPARE(companderNames().at(far.compander), QString("TX/RX"));
        QCOMPARE(toneText(far.txToneType, far.txToneCode), QString("D023N"));
        QCOMPARE(decodeChannel(img, 1023).name, QString("LAST"));        // name padded with zeros, as the radio saves it
        QVERIFY(decodeChannel(img, 4).empty);
        int used = 0;
        for (int i = 0; i < channelCount(img); ++i) used += !decodeChannel(img, i).empty;
        QCOMPARE(used, 7);
        for (int i : {0, 1, 2, 3, 599, 1023}) QVERIFY2(channelProblems(img, i).isEmpty(), qPrintable(channelProblems(img, i).join(';')));
        QVERIFY(channelProblems(img, 6).join(';').contains("Band marker"));
    }
    void fusionReencodingKeepsEverythingButBandMarkersAndNamePadding() {
        const QByteArray img = fixture("fusion_v7.bin");
        QByteArray out = img;
        for (int i = 0; i < channelCount(img); ++i) {
            const Channel c = decodeChannel(img, i);
            if (!c.empty) encodeChannel(out, i, c);
        }
        QCOMPARE(out.left(0x4000), img.left(0x4000));                    // channel records
        QCOMPARE(out.mid(0x4000, 1023 * 16), img.mid(0x4000, 1023 * 16)); // names
        QCOMPARE(out.mid(0x4000 + 1023 * 16, 16), QByteArray("LAST      ") + QByteArray(6, '\0'));
        QCOMPARE(out.mid(0x8800), img.mid(0x8800));                      // list names, VFOs, settings, calibration
        for (int i = 0; i < 1024; ++i) {
            QCOMPARE(quint8(out[0x8000 + 2 * i]) & 0xf8, quint8(img[0x8000 + 2 * i]) & 0xf8);     // only the 3 band bits may differ
            QCOMPARE(out[0x8001 + 2 * i], img[0x8001 + 2 * i]);
        }
        QCOMPARE(quint8(out[0x8000 + 2 * 1023]), quint8(0x86));          // the firmware's own bit 7 is kept
        QCOMPARE(quint8(out[0x8000 + 2 * 6]) & 7, 0);                     // 27 MHz belongs to band 0
    }
    void fusionEncodeWritesAndErasesAChannel() {
        QByteArray img = fixture("fusion_v7.bin");
        Channel c;
        c.empty = false;
        c.freq = 14550000; c.offset = 60000; c.shift = 2;
        c.txToneType = 1; c.txToneCode = 8;
        c.power = 7; c.step = 4; c.compander = 1; c.scanList = 17; c.txLock = true;
        c.scrambler = 5;                                                  // v4.3 only: not stored
        c.name = "NEW ONE";
        encodeChannel(img, 4, c);
        QCOMPARE(img.mid(4 * 16, 16), hex("f003de0060ea0000000810025c000400"));
        QCOMPARE(img.mid(0x8000 + 2 * 4, 2), hex("0a11"));                // compander TX, band 2; list 17
        QCOMPARE(img.mid(0x4000 + 4 * 16, 16), QByteArray("NEW ONE   ") + QByteArray(6, '\0'));
        Channel back = decodeChannel(img, 4);
        c.scrambler = 0;
        QCOMPARE(back, c);
        QVERIFY(channelProblems(img, 4).isEmpty());
        encodeChannel(img, 4, Channel{});
        QCOMPARE(img.mid(4 * 16, 16), QByteArray(16, '\xff'));
        QCOMPARE(img.mid(0x8000 + 2 * 4, 2), hex("0700"));
        QVERIFY(decodeChannel(img, 4).empty);
        QCOMPARE(channelBytes(img, 4), channelBytes(fixture("fusion_v7.bin"), 4));
        // a scan list number the firmware does not have is flagged
        img[0x8001] = 40;
        QVERIFY(channelProblems(img, 0).join(';').contains("scan list"));
    }
    void fusionScanListChoicesCarryTheListNames() {
        QByteArray img = fixture("fusion_v7.bin");
        const QStringList choices = scanListChoices(img);
        QCOMPARE(choices.size(), 26);
        QCOMPARE(choices.at(0), QString());
        QCOMPARE(choices.at(1), QString("1 PMR"));
        QCOMPARE(choices.at(2), QString("2 RPT"));
        QCOMPARE(choices.at(3), QString("3"));
        QCOMPARE(choices.at(24), QString("24 X"));
        QCOMPARE(choices.at(ScanListAll), QString("ALL"));
        QCOMPARE(settingValue(img, "listname0").toString(), QString("PMR"));
        QCOMPARE(settingValue(img, "listname2").toString(), QString());
        QVERIFY(setSettingValue(img, "listname2", "Air"));
        QCOMPARE(img.mid(0x880E + 8, 4), QByteArray("Air "));
        QCOMPARE(scanListChoices(img).at(3), QString("3 Air"));
        QVERIFY(setSettingValue(img, "listname0", ""));
        QCOMPARE(img.mid(0x880E, 4), QByteArray(4, '\xff'));
        QVERIFY(!setSettingValue(img, "listname1", "LONG"));
        QCOMPARE(img.mid(0x880E + 4, 4), QByteArray("RPT "));
    }
    void fusionReadsSettings() {
        const QByteArray img = fixture("fusion_v7.bin");
        auto shown = [&](const char *id) {
            const Setting *s = findSetting(Model::Fusion7, id);
            const int v = settingValue(img, id).toInt();
            return v >= 0 ? s->options.at(v) : QString("(not set)");
        };
        QCOMPARE(settingValue(img, "squelch").toInt(), 3);
        QCOMPARE(shown("tot"), QString("1 min"));
        QCOMPARE(shown("set_rxa_fm"), QString("MID"));
        QCOMPARE(shown("set_rxa_am"), QString("STOCK"));
        QCOMPARE(shown("set_nav"), QString("UP/DOWN (UV-K5 V3)"));
        QCOMPARE(shown("set_key"), QString("KEY_DOWN"));
        QCOMPARE(settingValue(img, "key_lock").toBool(), false);
        QCOMPARE(shown("vox"), QString("5"));
        QCOMPARE(shown("mic_gain"), QString("+16.0dB"));
        QCOMPARE(shown("backlight_min"), QString("1"));
        QCOMPARE(shown("backlight_max"), QString("10"));
        QCOMPARE(shown("rx_mode"), QString("FULL RX RESPOND"));
        QCOMPARE(settingValue(img, "ste").toBool(), true);
        QCOMPARE(shown("set_nfm"), QString("NARROWER"));
        QCOMPARE(settingValue(img, "button_beep").toBool(), true);
        QCOMPARE(shown("keyM_longpress_action"), QString("MONITOR"));
        QCOMPARE(shown("key1_longpress_action"), QString("FOX HUNT"));
        QCOMPARE(shown("key2_shortpress_action"), QString("SCAN"));
        QCOMPARE(shown("welcome_mode"), QString("Picture (LOGO)"));
        QCOMPARE(shown("TX_VFO"), QString("B"));
        QCOMPARE(shown("set_rxg"), QString("ON"));
        QCOMPARE(settingValue(img, "logo1").toString(), QString("K5 EDITOR"));
        QCOMPARE(settingValue(img, "logo2").toString(), QString("FUSION"));
        QCOMPARE(settingValue(img, "dtmf_preload_time").toInt(), 300);
        QCOMPARE(settingValue(img, "dtmf_dtmf_up_code").toString(), QString("123"));
        QCOMPARE(shown("slDef"), QString("MIX: the lists picked in the radio's menu"));
        QCOMPARE(settingValue(img, "slPriorEnab").toBool(), true);
        QCOMPARE(shown("slPriorCh1"), QString("Channel M1"));
        QCOMPARE(shown("slPriorCh2"), QString("Channel M600"));
        QCOMPARE(shown("call_channel"), QString("Channel M3"));
        QCOMPARE(shown("int_flock"), QString("CE HAM (144-146, 430-440)"));
        QCOMPARE(settingValue(img, "int_350en").toBool(), false);
        QCOMPARE(shown("backlight_on_TX_RX"), QString("TX"));
        QCOMPARE(settingValue(img, "mic_bar").toBool(), true);
        QCOMPARE(shown("battery_text"), QString("PERCENT"));
        QCOMPARE(settingValue(img, "live_DTMF_decoder").toBool(), true);
        QCOMPARE(shown("set_lck"), QString("KEYS + PTT"));
        QCOMPARE(shown("set_fnt"), QString("CAPS / ALT"));
        QCOMPARE(shown("set_tmr"), QString("ON"));
        QCOMPARE(shown("set_off_tmr"), QString("0h:30m"));
        QCOMPARE(shown("set_gui"), QString("CLASSIC"));
        QCOMPARE(shown("set_met"), QString("TINY"));
        QCOMPARE(shown("set_inv"), QString("ON"));
        QCOMPARE(settingValue(img, "set_contrast").toInt(), 12);
        QCOMPARE(shown("set_tot"), QString("VISUAL"));
        QCOMPARE(shown("set_eot"), QString("SOUND"));
        QCOMPARE(shown("set_pwr"), QString("5W"));
        QCOMPARE(shown("set_sav"), QString("LOGO"));
        QCOMPARE(shown("set_scn"), QString("FAST"));
        QCOMPARE(shown("set_ptt"), QString("ONEPUSH"));
    }
    void channelChoicesCarryTheChannelNames() {
        QByteArray img = fixture("fusion_v7.bin");
        const Setting *call = findSetting(Model::Fusion7, "call_channel"), *prior = findSetting(Model::Fusion7, "slPriorCh2");
        QCOMPARE(settingOptionText(img, *call, 0), QString("Channel M1  FUSION ONE"));
        QCOMPARE(settingOptionText(img, *call, 4), QString("Channel M5"));                 // empty slot
        QCOMPARE(settingOptionText(img, *call, 1023), QString("Channel M1024  LAST"));
        QCOMPARE(settingOptionText(img, *prior, 0), QString("None"));
        QCOMPARE(settingOptionText(img, *prior, 600), QString("Channel M600  FAR SLOT"));
        Channel c = decodeChannel(img, 1); c.name.clear(); encodeChannel(img, 1, c);
        QCOMPARE(settingOptionText(img, *prior, 2), QString("Channel M2  145.60000"));     // no name: its frequency
        QCOMPARE(settingOptionText(img, *findSetting(Model::Fusion7, "TX_VFO"), 1), QString("B"));
        const Setting *def = findSetting(Model::Fusion7, "slDef");
        QCOMPARE(settingOptionText(img, *def, 0), QString("List 1  PMR"));
        QCOMPARE(settingOptionText(img, *def, 1), QString("List 2  RPT"));
        QCOMPARE(settingOptionText(img, *def, 3), QString("List 4"));                      // no name
        QCOMPARE(settingOptionText(img, *def, 24), def->options.at(24));                   // MIX
        QCOMPARE(settingOptionText(img, *def, 25), def->options.at(25));                   // ALL
        QVERIFY(setSettingValue(img, "listname3", "DX"));
        QCOMPARE(settingOptionText(img, *def, 3), QString("List 4  DX"));
        const QByteArray v43 = fixture("f4hwn_v43.bin");
        QCOMPARE(settingOptionText(v43, *findSetting(Model::V43, "call_channel"), 1), QString("Channel M2  RPT VHF"));
        QCOMPARE(settingOptionText(v43, *findSetting(Model::V43, "sl2PriorCh1"), 9), QString("Channel M9  MARINE"));
        for (Model m : {Model::V43, Model::Fusion7}) {
            int pickers = 0;
            for (const Setting &s : settings(m)) pickers += s.channelsFrom >= 0;
            QCOMPARE(pickers, m == Model::V43 ? 7 : 3);
        }
    }
    void fusionWritingEverySettingBackChangesNothing() {
        const QByteArray img = fixture("fusion_v7.bin");
        QVERIFY(settings(Model::Fusion7).size() > 80);
        int checked = 0;
        for (const Setting &s : settings(Model::Fusion7)) {
            QVERIFY2(!s.group.isEmpty() && !s.label.isEmpty(), qPrintable(s.id));
            const QVariant v = settingValue(img, s.id);
            QVERIFY2(v.isValid(), qPrintable(s.id));
            if (s.kind == Setting::List && v.toInt() < 0) continue;
            if (s.kind == Setting::Int && (v.toInt() < s.min || v.toInt() > s.max)) continue;
            QByteArray out = img;
            QVERIFY2(setSettingValue(out, s.id, v), qPrintable(s.id));
            QVERIFY2(out == img, qPrintable(s.id));
            ++checked;
        }
        QVERIFY(checked > 60);
    }
    void fusionSettingsAreStoredAsTheFirmwareReadsThem() {
        QByteArray out = fixture("fusion_v7.bin");
        // 16-bit channel numbers, low byte first; "no channel" is 1024
        QVERIFY(setSettingValue(out, "call_channel", 999));               // Channel M1000
        QCOMPARE(out.mid(0xA135, 2), hex("e703"));
        QVERIFY(setSettingValue(out, "slPriorCh2", 0));                   // None
        QCOMPARE(out.mid(0xA133, 2), hex("0004"));
        QCOMPARE(settingValue(out, "slPriorCh2").toInt(), 0);
        QVERIFY(setSettingValue(out, "slPriorCh1", 1024));                // Channel M1024
        QCOMPARE(out.mid(0xA131, 2), hex("ff03"));
        // default scan list: 1-24, then MIX = 26 and ALL = 25, beside the priority switch in bit 7
        QVERIFY(setSettingValue(out, "slDef", 23));
        QCOMPARE(quint8(out[0xA130]), quint8(0x80 | 24));
        QVERIFY(setSettingValue(out, "slDef", 25));
        QCOMPARE(quint8(out[0xA130]), quint8(0x80 | 25));
        QVERIFY(setSettingValue(out, "slPriorEnab", false));
        QCOMPARE(quint8(out[0xA130]), quint8(25));
        // the scan speed bit is stored inverted
        QVERIFY(setSettingValue(out, "set_scn", 0));                      // NORMAL
        QCOMPARE(quint8(out[0xA15F]), quint8(0x67));
        // RX mode depends on the main VFO (B here); full watch is dual watch 3
        const struct { int value, cross, dual; } modes[] = {{0, 0, 0}, {1, 0, 2}, {2, 2, 0}, {3, 2, 2}, {4, 0, 3}, {5, 2, 3}};
        for (const auto &m : modes) {
            QVERIFY(setSettingValue(out, "rx_mode", m.value));
            QCOMPARE(int(quint8(out[0xA00A])), m.cross);
            QCOMPARE(int(quint8(out[0xA00C])), m.dual);
            QCOMPARE(settingValue(out, "rx_mode").toInt(), m.value);
        }
        QVERIFY(setSettingValue(out, "vox", 0));
        QCOMPARE(out.mid(0xA005, 2), hex("0000"));
        QVERIFY(setSettingValue(out, "set_lck", 3));
        QCOMPARE(quint8(out[0xA15A]), quint8(3));
        QVERIFY(setSettingValue(out, "set_nfm", 0));
        QCOMPARE(quint8(out[0xA00E]), quint8(0x01));                      // STE beside it stays on
        QVERIFY(!setSettingValue(out, "int_flock", 10));                  // UNLOCK ALL only from the radio's menu
        QVERIFY(!setSettingValue(out, "mic_gain", 9));
        QVERIFY(!setSettingValue(out, "tot", 2));                         // N/U
    }
    void fusionFirstWriteIntoUnsetByteStartsFromFirmwareDefaults() {
        QByteArray out(memSize(Model::Fusion7), '\xff');
        QCOMPARE(settingValue(out, "set_ptt").toInt(), -1);
        QCOMPARE(settingValue(out, "rx_mode").toInt(), -1);
        QCOMPARE(settingValue(out, "slDef").toInt(), -1);
        QCOMPARE(settingValue(out, "call_channel").toInt(), -1);
        QCOMPARE(settingValue(out, "slPriorCh1").toInt(), 0);             // None
        QVERIFY(setSettingValue(out, "set_ptt", 1));
        QCOMPARE(quint8(out[0xA15F]), quint8(0x03));                      // scan speed stays NORMAL, power and saver at 0
        QVERIFY(setSettingValue(out, "set_inv", 1));
        QCOMPARE(quint8(out[0xA15D]), quint8(0x1a));                      // contrast 10
        QVERIFY(setSettingValue(out, "key_lock", true));
        QCOMPARE(quint8(out[0xA004]), quint8(0x41));                      // arrow keys stay as on the UV-K5 V3
        QVERIFY(setSettingValue(out, "slPriorEnab", true));
        QCOMPARE(quint8(out[0xA130]), quint8(0x81));
        // after a full reset the display byte is not FF, but its bit 5 still marks it as never saved
        out[0xA15D] = char(0xef);
        QCOMPARE(settingValue(out, "set_contrast").toInt(), -1000);
        QCOMPARE(settingValue(out, "set_gui").toInt(), -1);
        QVERIFY(setSettingValue(out, "set_met", 1));
        QCOMPARE(quint8(out[0xA15D]), quint8(0x4a));
        QCOMPARE(settingValue(out, "set_contrast").toInt(), 10);
    }
    void fusionBlankImageIsEmptyAndTakesChannels() {
        QByteArray img = blankImage(Model::Fusion7);
        QCOMPARE(img.size(), 0xB190);
        for (int i = 0; i < 1024; ++i) {
            QVERIFY(decodeChannel(img, i).empty);
            QVERIFY(channelProblems(img, i).isEmpty());
        }
        QCOMPARE(freeSlotsFrom(img, 0), 1024);
        for (const Setting &s : settings(Model::Fusion7)) {
            const QVariant v = settingValue(img, s.id);
            QVERIFY2(v.isValid(), qPrintable(s.id));
            if (s.kind == Setting::List) QVERIFY2(v.toInt() >= 0, qPrintable(s.id));
            if (s.kind == Setting::Int) QVERIFY2(v.toInt() >= s.min && v.toInt() <= s.max, qPrintable(s.id));
        }
        QCOMPARE(settingValue(img, "logo1").toString(), QString("QUANSHENG"));
        QCOMPARE(img.mid(0x9000, 0x1000), QByteArray(0x1000, '\xff'));    // VFOs
        QCOMPARE(img.mid(0xA160), QByteArray(0xB190 - 0xA160, '\xff'));   // version stamp, mix, calibration
        ImportOptions o;
        o.firstSlot = 300;
        o.scanList = 5;
        const ImportResult r = importPreset(img, *findPresetGroup("pmr446"), o);
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.placed.first(), 300);
        const Channel c = decodeChannel(img, 315);
        QCOMPARE(c.name, QString("PMR 16"));
        QCOMPARE(c.scanList, 5);
        QCOMPARE(c.scanLists, 0);
        QVERIFY(channelProblems(img, 315).isEmpty());
        QCOMPARE(freeSlotsFrom(img, 0), 1024 - 16);
        // more channels than a v4.3 radio holds
        QByteArray full = blankImage(Model::Fusion7);
        int placed = 0;
        for (const PresetGroup &g : presetGroups()) {
            if (placed + g.channels.size() > 1024) break;
            QVERIFY(importPreset(full, g, {}).ok);
            placed += int(g.channels.size());
        }
        QVERIFY(placed > 200);
        QCOMPARE(freeSlotsFrom(full, 0), 1024 - placed);
    }
    void fusionPlanNeverTouchesCalibrationOrTheVersionStamp() {
        const QByteArray base = fixture("fusion_v7.bin");
        QByteArray work = base;
        for (int off : {0xA160, 0xA16F, 0xA178, 0xA200, 0xB000, 0xB100, 0xB18F}) work[off] = char(work[off] ^ 1);
        QVERIFY(planWrites(base, work).isEmpty());
        QVERIFY(differsOutsideWritable(base, work));
        QVERIFY(!differsOutsideWritable(base, base));
        work[0xA177] = char(work[0xA177] ^ 1);                 // last writable byte
        work[0xA15F] = char(work[0xA15F] ^ 1);                 // last byte before the version stamp
        work[0x3E70] = char(work[0x3E70] ^ 1);                 // channel 1000
        const auto plan = planWrites(base, work);
        QCOMPARE(plan.size(), 3);
        QCOMPARE(plan[0].offset, 0x3E70);
        QCOMPARE(plan[1].offset, 0xA158);
        QCOMPARE(plan[2].offset, 0xA170);
        for (const auto &b : plan) QCOMPARE(b.data.size(), 8);
        for (int o = 0; o < 0xB190; ++o)
            QCOMPARE(isWritable(Model::Fusion7, o), o < 0xA160 || (o >= 0xA170 && o < 0xA178));
        QVERIFY(!isWritable(Model::None, 0));
        // images for different firmwares are never compared
        QVERIFY(planWrites(fixture("f4hwn_v43.bin"), work).isEmpty());
    }
    void fusionReadsWholeMemoryAndWritesOnlyWhatChanged() {
        FakeRadio fake; fake.eeprom = fixture("fusion_v7.bin"); fake.firmware = "F4HWN v7.0.0";
        const QByteArray base = fake.eeprom;
        Radio radio(fake);
        QCOMPARE(radio.hello(), QString("F4HWN v7.0.0"));
        QCOMPARE(radio.readAll(readSizeForFirmware("F4HWN v7.0.0")), base);       // the size is not a whole number of packets
        QByteArray work = base;
        Channel c = decodeChannel(work, 599); c.name = "RENAMED"; c.scanList = 3; encodeChannel(work, 599, c);
        QVERIFY(setSettingValue(work, "squelch", 5));
        work[0xB010] = 0x11;                                                       // calibration differs in the image
        QTemporaryDir dir;
        const WriteResult r = writeToRadio(radio, base, work, {dir.path(), false, {}});
        QCOMPARE(r.status, WriteResult::Ok);
        QCOMPARE(r.radioImage.size(), 0xB190);
        QList<QPair<int, int>> expected{{0x4000 + 599 * 16, 8}, {0x8000 + 599 * 2 - 6, 8}, {0xA000, 8}};
        QCOMPARE(fake.writes, expected);
        QCOMPARE(decodeChannel(fake.eeprom, 599).name, QString("RENAMED"));
        QCOMPARE(decodeChannel(fake.eeprom, 599).scanList, 3);
        QCOMPARE(fake.eeprom.mid(0xA160), base.mid(0xA160));
        QVERIFY(fake.wasReset);
        QFile backup(r.backupPath);
        QVERIFY(backup.open(QIODevice::ReadOnly));
        QCOMPARE(backup.readAll(), base);
        QVERIFY(r.backupPath.contains("F4HWN-v7.0.0"));
    }
    void writeRefusesAnImageForTheOtherFirmware() {
        QTemporaryDir dir;
        {
            FakeRadio fake; fake.eeprom = fixture("fusion_v7.bin"); fake.firmware = "F4HWN v7.0.0";
            const QByteArray radioBefore = fake.eeprom, base = fixture("f4hwn_v43.bin");
            QByteArray work = base; setSettingValue(work, "squelch", 4);
            Radio radio(fake);
            const WriteResult r = writeToRadio(radio, base, work, {dir.path(), false, {}});
            QCOMPARE(r.status, WriteResult::WrongFirmware);
            QVERIFY(fake.writes.isEmpty());
            QCOMPARE(fake.eeprom, radioBefore);
        }
        {
            FakeRadio fake; fake.eeprom = fixture("f4hwn_v43.bin");
            const QByteArray radioBefore = fake.eeprom, base = fixture("fusion_v7.bin");
            QByteArray work = base; setSettingValue(work, "squelch", 4);
            Radio radio(fake);
            const WriteResult r = writeToRadio(radio, base, work, {dir.path(), false, {}});
            QCOMPARE(r.status, WriteResult::WrongFirmware);
            QVERIFY(fake.writes.isEmpty());
            QCOMPARE(fake.eeprom, radioBefore);
        }
        {
            FakeRadio fake; fake.eeprom = fixture("fusion_v7.bin"); fake.firmware = "F4HWN v7.1.0";
            const QByteArray base = fake.eeprom;
            QByteArray work = base; setSettingValue(work, "squelch", 4);
            Radio radio(fake);
            QCOMPARE(writeToRadio(radio, base, work, {dir.path(), false, {}}).status, WriteResult::UnsupportedFirmware);
            QVERIFY(fake.writes.isEmpty());
        }
    }
    void fusionWriteStopsWhenRadioChangedTheSameBlock() {
        FakeRadio fake; fake.eeprom = fixture("fusion_v7.bin"); fake.firmware = "F4HWN v7.0.0";
        const QByteArray base = fake.eeprom;
        QByteArray work = base; setSettingValue(work, "squelch", 5);       // 0xA001
        fake.eeprom[0xA002] = 0x20;                                         // radio changed its timeout
        fake.eeprom[0x9004] = 0x55;                                         // and saved VFO state elsewhere
        QTemporaryDir dir; Radio radio(fake);
        WriteResult r = writeToRadio(radio, base, work, {dir.path(), false, {}});
        QCOMPARE(r.status, WriteResult::Conflict);
        QCOMPARE(r.conflictOffsets, QList<int>{0xA000});
        QVERIFY(fake.writes.isEmpty());
        r = writeToRadio(radio, base, work, {dir.path(), true, {}});
        QCOMPARE(r.status, WriteResult::Ok);
        QCOMPARE(quint8(fake.eeprom[0xA001]), quint8(5));
        QCOMPARE(quint8(fake.eeprom[0x9004]), quint8(0x55));
    }
};

QTEST_GUILESS_MAIN(TestCore)
#include "test_core.moc"
