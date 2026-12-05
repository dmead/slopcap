#include "app/site.hpp"

#include <QLocale>
#include <QRegularExpression>
#include <QUrlQuery>

#include <cmath>
#include <vector>

namespace slopcap::app {

namespace {

bool inRange(double latitude, double longitude) { return std::abs(latitude) <= 90.0 && std::abs(longitude) <= 180.0; }

std::optional<Coordinates> pair(const QString& latitude, const QString& longitude) {
    bool a = false, b = false;
    const double lat = latitude.toDouble(&a), lon = longitude.toDouble(&b);
    if (!a || !b || !inRange(lat, lon)) return std::nullopt;
    return Coordinates{lat, lon};
}

const QString kNumber = QStringLiteral(R"(([-+]?\d{1,3}(?:\.\d+)?))");

/// A map page's address: the patterns in the order of how sure each is of meaning the place and not the view.
std::optional<Coordinates> fromAddress(const QString& text, QString* why) {
    static const QRegularExpression shortLink(R"(^https?://(maps\.app\.goo\.gl|goo\.gl/maps|g\.co/|bit\.ly|binged\.it|osm\.org/go|apple\.co)/?)",
                                              QRegularExpression::CaseInsensitiveOption);
    if (shortLink.match(text).hasMatch() || text.contains("maps.app.goo.gl", Qt::CaseInsensitive) || text.contains("goo.gl/maps", Qt::CaseInsensitive)) {
        if (why)
            *why = "That is a short link, which doesn't say where it leads. Open it in the browser and copy the address it "
                   "turns into, or right-click the place on the map and click its coordinates.";
        return std::nullopt;
    }
    struct Pattern {
        QString expression;
        bool lonFirst = false;
    };
    static const std::vector<Pattern> patterns = {
        {"!3d" + kNumber + "!4d" + kNumber},                                         // Google Maps: the pin
        {"[?&#]mlat=" + kNumber + ".*?[?&]mlon=" + kNumber},                         // OpenStreetMap: the marker
        {"[?&](?:q|query|ll|sll|center|destination|daddr|loc)=(?:loc:)?" + kNumber + "(?:,|%2C)\\s*" + kNumber},   // a query
        {"[?&]cp=" + kNumber + "(?:~|%7E)" + kNumber},                               // Bing
        {"/@" + kNumber + "," + kNumber},                                            // Google Maps: the view
        {"/(?:place|search|dir)/" + kNumber + ",\\+?" + kNumber},                    // Google Maps: a place given as numbers
        {"#map=\\d+(?:\\.\\d+)?/" + kNumber + "/" + kNumber},                        // OpenStreetMap: the view
        {"^geo:" + kNumber + "," + kNumber},                                         // a geo: address
    };
    for (const auto& p : patterns) {
        const auto m = QRegularExpression(p.expression, QRegularExpression::CaseInsensitiveOption).match(text);
        if (!m.hasMatch()) continue;
        if (const auto c = pair(m.captured(1), m.captured(2))) return c;
    }
    if (why) *why = "That address has no coordinates in it. On the map, right-click the place and click the coordinates at the top of the menu.";
    return std::nullopt;
}

/// Coordinates as people write them: numbers, their marks, and N S E W.
std::optional<Coordinates> fromWriting(QString text, QString* why) {
    // the marks of degrees, minutes and seconds in their many spellings become spaces: the numbers' order says what each is
    text.replace(QRegularExpression(QStringLiteral(R"([°º˚′’'‘″”"“]|\bdeg(?:rees?)?\b|\bmin(?:utes?)?\b|\bsec(?:onds?)?\b)"),
                                    QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption),
                 " ");
    text.replace(QChar(0x2212), '-');   // a typeset minus sign
    // which is which, where it is said in words
    static const QRegularExpression latWord(R"(\blat(?:itude)?\b\s*[:=]?)", QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression lonWord(R"(\b(?:lon|long|lng|longitude)\b\s*[:=]?)", QRegularExpression::CaseInsensitiveOption);
    const auto latAt = latWord.match(text), lonAt = lonWord.match(text);
    const bool worded = latAt.hasMatch() && lonAt.hasMatch();
    const bool wordedLonFirst = worded && lonAt.capturedStart() < latAt.capturedStart();
    if (latAt.hasMatch() != lonAt.hasMatch()) return std::nullopt;
    text.replace(latWord, " ");
    text.replace(lonWord, " ");
    // (north, south, east and west written out)
    static const std::pair<const char*, const char*> words[] = {{"north", "N"}, {"south", "S"}, {"east", "E"}, {"west", "W"}};
    for (const auto& [word, letter] : words)
        text.replace(QRegularExpression(QString("\\b%1\\b").arg(word), QRegularExpression::CaseInsensitiveOption), letter);

    // what is left must be numbers, the four letters and punctuation between them: anything else is not coordinates
    static const QRegularExpression token(R"(([-+]?\d+(?:\.\d+)?)|([NSEWnsew])(?![A-Za-z])|([A-Za-z]+)|([^\sA-Za-z\d]))");
    struct Item {
        bool number = false;
        double value = 0;
        bool negative = false;   ///< written with a minus sign (kept apart: "-0 30" is south of the equator)
        QChar letter;
    };
    std::vector<Item> items;
    for (auto it = token.globalMatch(text); it.hasNext();) {
        const auto m = it.next();
        if (!m.captured(1).isEmpty()) items.push_back({true, std::abs(m.captured(1).toDouble()), m.captured(1).startsWith('-'), {}});
        else if (!m.captured(2).isEmpty()) items.push_back({false, 0, false, m.captured(2).at(0).toUpper()});
        else if (!m.captured(3).isEmpty()) return std::nullopt;                       // a word: this is prose
        else if (!QStringLiteral(",;()[]/|").contains(m.captured(4))) return std::nullopt;   // something that isn't a separator
    }
    std::vector<Item> numbers, letters;
    for (const auto& i : items) (i.number ? numbers : letters).push_back(i);
    if (numbers.size() != 2 && numbers.size() != 4 && numbers.size() != 6) return std::nullopt;
    if (!letters.empty() && letters.size() != 2) return std::nullopt;

    // each half of the numbers is one coordinate: degrees, then minutes, then seconds
    const std::size_t each = numbers.size() / 2;
    double value[2] = {0, 0};
    bool negative[2] = {false, false};
    for (int c = 0; c < 2; ++c) {
        double scale = 1;
        for (std::size_t k = 0; k < each; ++k, scale *= 60) {
            const Item& n = numbers[static_cast<std::size_t>(c) * each + k];
            if (k > 0 && (n.negative || n.value >= 60)) return std::nullopt;   // minutes and seconds: 0 to 60, unsigned
            if (k + 1 < each && n.value != std::floor(n.value)) return std::nullopt;   // only the last part has a fraction
            if (k == 0) negative[c] = n.negative;
            value[c] += n.value / scale;
        }
    }
    bool lonFirst = wordedLonFirst;
    if (letters.size() == 2) {
        const QChar a = letters[0].letter, b = letters[1].letter;
        const bool aLat = a == 'N' || a == 'S', bLat = b == 'N' || b == 'S';
        if (aLat == bLat) return std::nullopt;   // two latitudes, or two longitudes
        if (negative[0] || negative[1]) return std::nullopt;   // a letter and a sign both: which is meant?
        lonFirst = !aLat;
        negative[0] = a == 'S' || a == 'W';
        negative[1] = b == 'S' || b == 'W';
    }
    for (int c = 0; c < 2; ++c)
        if (negative[c]) value[c] = -value[c];
    const double lat = lonFirst ? value[1] : value[0], lon = lonFirst ? value[0] : value[1];
    if (!inRange(lat, lon)) {
        if (why) *why = "A latitude is between -90 and 90 and a longitude between -180 and 180: latitude first, then longitude.";
        return std::nullopt;
    }
    return Coordinates{lat, lon};
}

}  // namespace

std::optional<Coordinates> coordinatesIn(const QString& given, QString* why) {
    if (why) why->clear();
    const QString text = given.trimmed();
    if (text.isEmpty() || text.size() > 2000) return std::nullopt;
    static const QRegularExpression address(R"(^(?:[a-z][a-z0-9+.-]*://|geo:|www\.))", QRegularExpression::CaseInsensitiveOption);
    if (address.match(text).hasMatch()) return fromAddress(text, why);
    if (text.size() > 120) return std::nullopt;
    return fromWriting(text, why);
}

QString coordinatesText(double latitude, double longitude) {
    return QString("%1° %2, %3° %4")
        .arg(std::abs(latitude), 0, 'f', 4)
        .arg(latitude < 0 ? 'S' : 'N')
        .arg(std::abs(longitude), 0, 'f', 4)
        .arg(longitude < 0 ? 'W' : 'E');
}

QUrl mapUrl() { return QUrl("https://www.google.com/maps"); }

QUrl mapUrl(double latitude, double longitude) {
    // (Google's documented "Maps URLs" form: a pin at the place)
    QUrl url("https://www.google.com/maps/search/");
    QUrlQuery q;
    q.addQueryItem("api", "1");
    q.addQueryItem("query", QString("%1,%2").arg(latitude, 0, 'f', 5).arg(longitude, 0, 'f', 5));
    url.setQuery(q);
    return url;
}

int siteNamed(const QList<SavedSite>& sites, const QString& name) {
    for (int i = 0; i < sites.size(); ++i)
        if (sites[i].name.trimmed().compare(name.trimmed(), Qt::CaseInsensitive) == 0) return i;
    return -1;
}

int siteAt(const QList<SavedSite>& sites, double latitude, double longitude) {
    for (int i = 0; i < sites.size(); ++i)
        if (std::abs(sites[i].latitude - latitude) < 1e-5 && std::abs(sites[i].longitude - longitude) < 1e-5) return i;
    return -1;
}

}  // namespace slopcap::app
