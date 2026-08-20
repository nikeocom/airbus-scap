#include "scap/AeroLabelTable.h"

#include "scap/FileIo.h"
#include "scap/Str.h"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace scap {

namespace {

// EDAS files quote some tokens ("FCZMAX ", "-", ...). Strip surrounding quotes
// and whitespace.
std::string unquote(const std::string &s)
{
    std::string t = str::trim(s);
    if (t.size() >= 2 && t.front() == '"' && t.back() == '"')
        t = t.substr(1, t.size() - 2);
    return str::trim(t);
}

// Tokenize a line into quoted ("...") and/or whitespace-separated tokens,
// stripping the surrounding quotes.
std::vector<std::string> tokenizeQuoted(const std::string &line)
{
    std::vector<std::string> out;
    std::size_t i = 0;
    const std::size_t n = line.size();
    while (i < n) {
        while (i < n && std::isspace(static_cast<unsigned char>(line[i])))
            ++i;
        if (i >= n)
            break;
        if (line[i] == '"') {
            ++i;
            const std::size_t start = i;
            while (i < n && line[i] != '"')
                ++i;
            out.push_back(str::trim(line.substr(start, i - start)));
            if (i < n)
                ++i; // closing quote
        } else {
            const std::size_t start = i;
            while (i < n && !std::isspace(static_cast<unsigned char>(line[i])))
                ++i;
            out.push_back(line.substr(start, i - start));
        }
    }
    return out;
}

bool isDirective(const std::string &line)
{
    const std::string t = str::trim(line);
    return !t.empty() && t.front() == '<';
}

bool isSection(const std::string &line)
{
    const std::string t = str::trim(line);
    return t.size() >= 2 && t.front() == '[' && t.back() == ']';
}

// Directive lines look like "<Tag>   payload". Return the tag (without <>) and
// the payload after the closing '>'.
bool splitDirective(const std::string &line, std::string *tag, std::string *payload)
{
    const std::string t = str::trim(line);
    const std::size_t close = t.find('>');
    if (t.empty() || t.front() != '<' || close == std::string::npos)
        return false;
    *tag = t.substr(1, close - 1);
    *payload = str::trim(t.substr(close + 1));
    return true;
}

} // namespace

bool AeroLabel::evaluate(double iso, double x, double *y) const
{
    if (isoCurves.empty())
        return false;

    // Pick the curve whose iso value is closest to the requested one.
    const AeroIsoCurve *best = &isoCurves.front();
    double bestDelta = std::fabs(isoCurves.front().isoValue - iso);
    for (const AeroIsoCurve &c : isoCurves) {
        const double d = std::fabs(c.isoValue - iso);
        if (d < bestDelta) {
            bestDelta = d;
            best = &c;
        }
    }
    if (best->points.empty())
        return false;

    const auto &pts = best->points;
    if (x <= pts.front().first) {
        if (y) *y = pts.front().second;
        return true;
    }
    if (x >= pts.back().first) {
        if (y) *y = pts.back().second;
        return true;
    }
    for (std::size_t i = 0; i + 1 < pts.size(); ++i) {
        if (x >= pts[i].first && x <= pts[i + 1].first) {
            const double x0 = pts[i].first, x1 = pts[i + 1].first;
            const double t = (x1 == x0) ? 0.0 : (x - x0) / (x1 - x0);
            if (y) *y = pts[i].second + t * (pts[i + 1].second - pts[i].second);
            return true;
        }
    }
    if (y) *y = pts.back().second;
    return true;
}

namespace {

double interpPoints(const std::vector<std::pair<double, double>> &pts, double x)
{
    if (pts.empty())
        return 0.0;
    if (x <= pts.front().first)
        return pts.front().second;
    if (x >= pts.back().first)
        return pts.back().second;
    for (std::size_t i = 0; i + 1 < pts.size(); ++i) {
        if (x >= pts[i].first && x <= pts[i + 1].first) {
            const double x0 = pts[i].first, x1 = pts[i + 1].first;
            const double t = (x1 == x0) ? 0.0 : (x - x0) / (x1 - x0);
            return pts[i].second + t * (pts[i + 1].second - pts[i].second);
        }
    }
    return pts.back().second;
}

// Interpolate along the iso dimension within one super-iso family:
// the curves are (isoValue -> curve(x)); pick bracketing isos and blend.
bool interpIsoFamily(const std::vector<const AeroIsoCurve *> &family, double iso, double x, double *y)
{
    if (family.empty())
        return false;
    const AeroIsoCurve *lo = nullptr, *hi = nullptr;
    for (const AeroIsoCurve *c : family) {
        if (c->isoValue <= iso && (lo == nullptr || c->isoValue > lo->isoValue))
            lo = c;
        if (c->isoValue >= iso && (hi == nullptr || c->isoValue < hi->isoValue))
            hi = c;
    }
    if (lo == nullptr)
        lo = hi;
    if (hi == nullptr)
        hi = lo;
    if (lo == nullptr)
        return false;
    const double ylo = interpPoints(lo->points, x);
    const double yhi = interpPoints(hi->points, x);
    if (lo == hi || hi->isoValue == lo->isoValue) {
        if (y) *y = ylo;
        return true;
    }
    const double t = (iso - lo->isoValue) / (hi->isoValue - lo->isoValue);
    if (y) *y = ylo + t * (yhi - ylo);
    return true;
}

} // namespace

bool AeroLabel::evaluate3(double superIso, double iso, double x, double *y) const
{
    if (isoCurves.empty())
        return false;

    // Group curves by super-iso value (file order keeps families contiguous).
    std::vector<double> superValues;
    for (const AeroIsoCurve &c : isoCurves) {
        const double v = c.hasSuperIso ? c.superIsoValue : 0.0;
        if (superValues.empty() || superValues.back() != v)
            superValues.push_back(v);
    }

    auto familyFor = [this](double v) {
        std::vector<const AeroIsoCurve *> fam;
        for (const AeroIsoCurve &c : isoCurves)
            if ((c.hasSuperIso ? c.superIsoValue : 0.0) == v)
                fam.push_back(&c);
        return fam;
    };

    std::sort(superValues.begin(), superValues.end());
    const double s = std::clamp(superIso, superValues.front(), superValues.back());
    double lo = superValues.front();
    double hi = superValues.back();
    for (double v : superValues) {
        if (v <= s)
            lo = v;
    }
    for (auto it = superValues.rbegin(); it != superValues.rend(); ++it) {
        if (*it >= s)
            hi = *it;
    }

    double ylo = 0.0, yhi = 0.0;
    if (!interpIsoFamily(familyFor(lo), iso, x, &ylo))
        return false;
    if (!interpIsoFamily(familyFor(hi), iso, x, &yhi))
        return false;
    if (hi == lo) {
        if (y) *y = ylo;
        return true;
    }
    const double t = (s - lo) / (hi - lo);
    if (y) *y = ylo + t * (yhi - ylo);
    return true;
}

AeroLabelTable::LoadResult AeroLabelTable::loadFile(const std::string &path)
{
    LoadResult result;
    bool ok = false;
    const std::string content = io::readFile(path, &ok);
    if (!ok) {
        result.diagnostics.push_back({Diagnostic::Severity::Error,
                                      "Unable to open aero label file: " + path, path, 0});
        return result;
    }
    return parse(content, path);
}

AeroLabelTable::LoadResult AeroLabelTable::parse(const std::string &payload, const std::string &source)
{
    LoadResult result;

    std::vector<std::string> lines = str::split(payload, '\n', false);
    for (std::string &l : lines) {
        if (!l.empty() && l.back() == '\r')
            l.pop_back();
    }

    AeroLabel *current = nullptr;
    AeroIsoCurve *curve = nullptr;
    bool collecting = false;      // inside a <valeurs> numeric data block
    bool collectingRows = false;  // inside a <Valeurs> string-table block
    double superIso = 0.0;        // current <Valeur du Super-Iso (n)> value
    bool hasSuperIso = false;

    for (std::size_t i = 0; i < lines.size(); ++i) {
        const std::string &raw = lines[i];
        const std::string trimmed = str::trim(raw);
        if (trimmed.empty())
            continue;

        if (isSection(trimmed)) {
            const std::string name = str::toUpper(trimmed.substr(1, trimmed.size() - 2));
            // Skip meta sections like [Banque]; treat any [NAME] as a label.
            AeroLabel label;
            label.name = name;
            auto inserted = result.table.m_labels.emplace(name, std::move(label));
            current = &inserted.first->second;
            curve = nullptr;
            collecting = false;
            collectingRows = false;
            superIso = 0.0;
            hasSuperIso = false;
            continue;
        }

        if (isDirective(trimmed)) {
            collecting = false;
            collectingRows = false;
            std::string tag, pay;
            if (!splitDirective(trimmed, &tag, &pay) || current == nullptr)
                continue;

            if (tag == "Titre Label") {
                current->title = unquote(pay);
            } else if (tag == "Nom des variables") {
                current->variableNames.clear();
                for (const std::string &tok : str::splitWs(pay))
                    current->variableNames.push_back(unquote(tok));
            } else if (str::startsWith(tag, "Valeur du Super-Iso")) {
                bool okv = false;
                const double v = str::toDouble(pay, &okv);
                superIso = okv ? v : 0.0;
                hasSuperIso = true;
            } else if (str::startsWith(tag, "Valeur de l'Iso")) {
                bool okv = false;
                const double v = str::toDouble(pay, &okv);
                current->isoCurves.push_back(AeroIsoCurve{});
                curve = &current->isoCurves.back();
                curve->isoValue = okv ? v : 0.0;
                curve->superIsoValue = superIso;
                curve->hasSuperIso = hasSuperIso;
            } else if (tag == "valeurs") {
                // Numeric (x, y) pairs follow. 1-D COURBE labels have no
                // "Valeur de l'Iso" row; synthesise a single curve so CONF→DCLMAX
                // (and similar) tables are still interpolable.
                if (curve == nullptr && current != nullptr) {
                    current->isoCurves.push_back(AeroIsoCurve{});
                    curve = &current->isoCurves.back();
                }
                collecting = (curve != nullptr);
            } else if (tag == "Valeurs") {
                // Quoted string-table rows; the first row may share this line.
                collectingRows = true;
                const std::vector<std::string> row = tokenizeQuoted(pay);
                if (!row.empty())
                    current->rows.push_back(row);
            }
            continue;
        }

        if (collectingRows && current != nullptr) {
            const std::vector<std::string> row = tokenizeQuoted(trimmed);
            if (!row.empty())
                current->rows.push_back(row);
            else
                collectingRows = false;
            continue;
        }

        // Non-directive, non-section line: numeric data if we are collecting.
        if (collecting && curve != nullptr) {
            const std::vector<std::string> toks = str::splitWs(trimmed);
            if (toks.size() == 2) {
                bool okx = false, oky = false;
                const double x = str::toDouble(toks[0], &okx);
                const double y = str::toDouble(toks[1], &oky);
                if (okx && oky)
                    curve->points.push_back({x, y});
                else
                    collecting = false;
            } else {
                collecting = false;
            }
        }
    }

    // Keep every curve's points x-ascending for interpolation.
    for (auto &kv : result.table.m_labels)
        for (AeroIsoCurve &c : kv.second.isoCurves)
            std::sort(c.points.begin(), c.points.end(),
                      [](const std::pair<double, double> &a, const std::pair<double, double> &b) {
                          return a.first < b.first;
                      });

    result.ok = !result.table.m_labels.empty();
    if (!result.ok)
        result.diagnostics.push_back({Diagnostic::Severity::Warning,
                                      "No aero labels parsed", source, 0});
    return result;
}

const AeroLabel *AeroLabelTable::label(const std::string &name) const
{
    const auto it = m_labels.find(str::toUpper(name));
    return it == m_labels.end() ? nullptr : &it->second;
}

double AeroLabelTable::fczmaxIsoForConfig(const std::string &configToken) const
{
    // Normalize: keep only the meaningful config token, upper-case, strip
    // "CONF", spaces and underscores -> e.g. "CONF 1+F" -> "1+F".
    std::string want = str::toUpper(configToken);
    const std::size_t c = want.find("CONF");
    if (c != std::string::npos)
        want = want.substr(c + 4);
    std::string norm;
    for (char ch : want)
        if (ch != ' ' && ch != '_')
            norm.push_back(ch);

    const AeroLabel *findConf = label("FINDCONF");
    if (findConf != nullptr) {
        // Rows look like {code, "CONF_2", "2215"}; match on the CONF_* column.
        for (const std::vector<std::string> &row : findConf->rows) {
            for (const std::string &cell : row) {
                std::string cellNorm = str::toUpper(cell);
                const std::size_t cc = cellNorm.find("CONF");
                if (cc == std::string::npos)
                    continue;
                cellNorm = cellNorm.substr(cc + 4);
                std::string cn;
                for (char ch : cellNorm)
                    if (ch != ' ' && ch != '_')
                        cn.push_back(ch);
                if (cn == norm) {
                    // The iso value is the last numeric-looking cell in the row.
                    for (auto rit = row.rbegin(); rit != row.rend(); ++rit) {
                        bool okv = false;
                        const double v = str::toDouble(*rit, &okv);
                        if (okv)
                            return v;
                    }
                }
            }
        }
    }
    return -1.0;
}

double AeroLabelTable::wingAreaM2() const
{
    const AeroLabel *voilure = label("FVOILURE");
    if (voilure == nullptr)
        return -1.0;
    for (const std::vector<std::string> &row : voilure->rows) {
        for (const std::string &cell : row) {
            bool okv = false;
            const double v = str::toDouble(cell, &okv);
            if (okv && v > 0.0)
                return v;
        }
    }
    return -1.0;
}

double AeroLabelTable::minControlSpeedCas(double ratingIndex,
                                          double pressureAltitudeFt,
                                          double deltaIsaC) const
{
    const AeroLabel *v = label("FPVMCA");
    if (v == nullptr || v->isoCurves.empty())
        return -1.0;
    double y = 0.0;
    if (!v->evaluate3(ratingIndex, pressureAltitudeFt, deltaIsaC, &y))
        return -1.0;
    return y;
}

double AeroLabelTable::stallSpeedCas(const std::string &configToken,
                                     double weightKg,
                                     double wingAreaM2,
                                     double pressureAltitudeFt,
                                     double clMaxScale) const
{
    const AeroLabel *cz = label("FCZMAX");
    if (cz == nullptr || cz->isoCurves.empty() || weightKg <= 0.0 || wingAreaM2 <= 0.0)
        return -1.0;

    double iso = fczmaxIsoForConfig(configToken);
    if (iso < 0.0)
        iso = cz->isoCurves.front().isoValue; // fall back to first curve

    constexpr double rho0 = 1.225;   // ISA sea-level density (CAS reference)
    constexpr double p0 = 101325.0;  // ISA sea-level pressure
    constexpr double g = 9.80665;
    constexpr double gamma = 1.4;
    constexpr double R = 287.05287;
    const double a0 = std::sqrt(gamma * R * 288.15);

    // Static pressure at the pressure altitude (ISA troposphere).
    const double hM = pressureAltitudeFt * 0.3048;
    const double p = p0 * std::pow(1.0 - 0.0065 * hM / 288.15, 5.25588);

    // Certified takeoff speeds are established at the forward CG limit, where
    // the achievable CLmax exceeds the FCZMAX reference-condition value:
    //   CLmax = FCZMAX(conf, M) + FDCZMAXCG(conf, DXCG)
    //   DXCG  = FCG0T(conf, W) - reference CG (FREFERENCE index 1, 0.15)
    // Verified against the golden AE214 cases: reproduces the implied CLmax
    // (previously approximated by a flat +2.9% factor) to <0.006, i.e. Vs to
    // ~0.2 kt, including its weight dependence via the FCG0T breakpoint.
    double cgClIncrement = 0.0;
    const AeroLabel *frontCg = label("FCG0T");
    const AeroLabel *dClCg = label("FDCZMAXCG");
    if (frontCg != nullptr && !frontCg->isoCurves.empty()
        && dClCg != nullptr && !dClCg->isoCurves.empty()) {
        double referenceCg = 0.15;
        const AeroLabel *reference = label("FREFERENCE");
        if (reference != nullptr) {
            double y = referenceCg;
            if (reference->evaluate(1.0, iso, &y) && y > 0.0 && y < 1.0)
                referenceCg = y;
        }
        double forwardCg = 0.0;
        double increment = 0.0;
        if (frontCg->evaluate(iso, weightKg, &forwardCg)
            && dClCg->evaluate(iso, forwardCg - referenceCg, &increment)) {
            cgClIncrement = increment;
        }
    }

    double clmax = 2.2;
    double vs = 0.0;
    for (int it = 0; it < 40; ++it) {
        vs = std::sqrt(2.0 * weightKg * g / (rho0 * wingAreaM2 * clmax));
        // Compressible CAS -> Mach at the field pressure altitude.
        const double qc = p0 * (std::pow(1.0 + 0.2 * (vs / a0) * (vs / a0), 3.5) - 1.0);
        const double mach = std::sqrt(5.0 * (std::pow(qc / p + 1.0, 1.0 / 3.5) - 1.0));
        double y = clmax;
        if (cz->evaluate(iso, mach, &y) && y > 0.0)
            clmax = (y + cgClIncrement) * clMaxScale;
    }
    return vs;
}

double AeroLabelTable::netThrustPerEngineN(double deltaIsaC,
                                           double pressureAltitudeFt,
                                           double mach) const
{
    const AeroLabel *fn = label("RFNIT0N11");
    if (fn == nullptr || fn->isoCurves.empty())
        return -1.0;
    double y = 0.0;
    if (!fn->evaluate3(deltaIsaC, pressureAltitudeFt, mach, &y))
        return -1.0;
    return y;
}

double AeroLabelTable::deltaVrKt(double v2VsRatio,
                                 double pressureAltitudeFt,
                                 double thrustToWeight,
                                 double runwayState) const
{
    // FINDRWS: 1 dry, 2 wet, 3 water 1/4, 4 water 1/2, 5 slush 1/4, 6 slush 1/2,
    // 7 compacted snow, 8 icy, 9+ snow. Dry/wet/icy/compacted share FTORDVRDRY.
    const int rws = static_cast<int>(std::lround(runwayState));
    const char *tableName = "FTORDVRDRY";
    if (rws == 3)
        tableName = "FTORDVRW12";
    else if (rws == 4)
        tableName = "FTORDVRW14";
    else if (rws == 5)
        tableName = "FTORDVRS12";
    else if (rws == 6)
        tableName = "FTORDVRS14";

    const AeroLabel *dvr = label(tableName);
    if (dvr == nullptr || dvr->isoCurves.empty())
        dvr = label("FTORDVRDRY");
    if (dvr == nullptr || dvr->isoCurves.empty())
        return -1.0;
    double y = 0.0;
    if (!dvr->evaluate3(v2VsRatio, pressureAltitudeFt, thrustToWeight, &y))
        return -1.0;

    // FDDVRRATIN is a small extra ΔV keyed by rating (iso) and runway state.
    const AeroLabel *extra = label("FDDVRRATIN");
    if (extra != nullptr && !extra->isoCurves.empty() && rws >= 1) {
        double add = 0.0;
        if (extra->evaluate(1.0, static_cast<double>(rws), &add))
            y += add;
    }
    return y;
}

} // namespace scap
