#include <nxgallery/i18n.hpp>

#include <array>
#include <atomic>
#include <cstdio>

namespace nxgallery {
namespace {

struct LocaleTable {
    const char *entries[kTextKeyCount]{};

    constexpr const char *&operator[](std::size_t index) { return entries[index]; }
    constexpr const char *operator[](std::size_t index) const { return entries[index]; }
};

constexpr std::size_t k(TextKey key) noexcept {
    return static_cast<std::size_t>(key);
}

constexpr bool table_complete(const LocaleTable &table) noexcept {
    for (std::size_t index = 0; index < kTextKeyCount; ++index) {
        if (table[index] == nullptr || table[index][0] == '\0') return false;
    }
    return true;
}

#include "i18n_en_cjk.inc"
#include "i18n_europe.inc"

constexpr LocaleTable kTableEn = make_en_table();
constexpr LocaleTable kTableJa = make_ja_table();
constexpr LocaleTable kTableKo = make_ko_table();
constexpr LocaleTable kTableZhHans = make_zh_hans_table();
constexpr LocaleTable kTableZhHant = make_zh_hant_table();
constexpr LocaleTable kTableFr = make_fr_table();
constexpr LocaleTable kTableDe = make_de_table();
constexpr LocaleTable kTableIt = make_it_table();
constexpr LocaleTable kTableEs = make_es_table();
constexpr LocaleTable kTableNl = make_nl_table();
constexpr LocaleTable kTablePtPt = make_pt_pt_table();
constexpr LocaleTable kTablePtBr = make_pt_br_table();
constexpr LocaleTable kTableRu = make_ru_table();

static_assert(table_complete(kTableEn), "en translation table has missing entries");
static_assert(table_complete(kTableJa), "ja translation table has missing entries");
static_assert(table_complete(kTableKo), "ko translation table has missing entries");
static_assert(table_complete(kTableZhHans), "zh-Hans translation table has missing entries");
static_assert(table_complete(kTableZhHant), "zh-Hant translation table has missing entries");
static_assert(table_complete(kTableFr), "fr translation table has missing entries");
static_assert(table_complete(kTableDe), "de translation table has missing entries");
static_assert(table_complete(kTableIt), "it translation table has missing entries");
static_assert(table_complete(kTableEs), "es translation table has missing entries");
static_assert(table_complete(kTableNl), "nl translation table has missing entries");
static_assert(table_complete(kTablePtPt), "pt-PT translation table has missing entries");
static_assert(table_complete(kTablePtBr), "pt-BR translation table has missing entries");
static_assert(table_complete(kTableRu), "ru translation table has missing entries");

constexpr std::array<const LocaleTable *, kLocaleCount> kTables{
    &kTableEn,
    &kTableJa,
    &kTableKo,
    &kTableZhHans,
    &kTableZhHant,
    &kTableFr,
    &kTableDe,
    &kTableIt,
    &kTableEs,
    &kTableNl,
    &kTablePtPt,
    &kTablePtBr,
    &kTableRu,
};

constexpr std::array<const char *, kLocaleCount> kBcp47Codes{
    "en",
    "ja",
    "ko",
    "zh-Hans",
    "zh-Hant",
    "fr",
    "de",
    "it",
    "es",
    "nl",
    "pt-PT",
    "pt-BR",
    "ru",
};

std::atomic<Locale> g_active_locale{Locale::En};

std::size_t locale_index(Locale locale) noexcept {
    const auto index = static_cast<std::size_t>(locale);
    return index < kLocaleCount ? index : 0;
}

std::string substitute(std::string_view pattern,
                       std::string_view arg0,
                       bool has_arg1,
                       std::string_view arg1) {
    std::string output;
    output.reserve(pattern.size() + arg0.size() + arg1.size());
    for (std::size_t index = 0; index < pattern.size(); ++index) {
        if (index + 2 < pattern.size() && pattern[index] == '{' &&
            pattern[index + 2] == '}') {
            if (pattern[index + 1] == '0') {
                output.append(arg0);
                index += 2;
                continue;
            }
            if (has_arg1 && pattern[index + 1] == '1') {
                output.append(arg1);
                index += 2;
                continue;
            }
        }
        output.push_back(pattern[index]);
    }
    return output;
}

bool is_wide_codepoint(std::uint32_t cp) noexcept {
    return (cp >= 0x1100U && cp <= 0x115FU) ||
           (cp >= 0x2E80U && cp <= 0x303EU) ||
           (cp >= 0x3041U && cp <= 0x33FFU) ||
           (cp >= 0x3400U && cp <= 0x4DBFU) ||
           (cp >= 0x4E00U && cp <= 0x9FFFU) ||
           (cp >= 0xA960U && cp <= 0xA97CU) ||
           (cp >= 0xAC00U && cp <= 0xD7A3U) ||
           (cp >= 0xF900U && cp <= 0xFAFFU) ||
           (cp >= 0xFE10U && cp <= 0xFE6BU) ||
           (cp >= 0xFF01U && cp <= 0xFF60U) ||
           (cp >= 0xFFE0U && cp <= 0xFFE6U) ||
           (cp >= 0x20000U && cp <= 0x3FFFDU);
}

std::size_t utf8_decode_one(std::string_view value, std::size_t offset,
                            std::uint32_t &codepoint) noexcept {
    const auto lead = static_cast<unsigned char>(value[offset]);
    if (lead < 0x80U) {
        codepoint = lead;
        return 1;
    }
    if ((lead & 0xE0U) == 0xC0U && offset + 1 < value.size()) {
        const auto b1 = static_cast<unsigned char>(value[offset + 1]);
        if ((b1 & 0xC0U) == 0x80U) {
            codepoint = ((lead & 0x1FU) << 6U) | (b1 & 0x3FU);
            return 2;
        }
    } else if ((lead & 0xF0U) == 0xE0U && offset + 2 < value.size()) {
        const auto b1 = static_cast<unsigned char>(value[offset + 1]);
        const auto b2 = static_cast<unsigned char>(value[offset + 2]);
        if ((b1 & 0xC0U) == 0x80U && (b2 & 0xC0U) == 0x80U) {
            codepoint = ((lead & 0x0FU) << 12U) | ((b1 & 0x3FU) << 6U) |
                        (b2 & 0x3FU);
            return 3;
        }
    } else if ((lead & 0xF8U) == 0xF0U && offset + 3 < value.size()) {
        const auto b1 = static_cast<unsigned char>(value[offset + 1]);
        const auto b2 = static_cast<unsigned char>(value[offset + 2]);
        const auto b3 = static_cast<unsigned char>(value[offset + 3]);
        if ((b1 & 0xC0U) == 0x80U && (b2 & 0xC0U) == 0x80U &&
            (b3 & 0xC0U) == 0x80U) {
            codepoint = ((lead & 0x07U) << 18U) | ((b1 & 0x3FU) << 12U) |
                        ((b2 & 0x3FU) << 6U) | (b3 & 0x3FU);
            return 4;
        }
    }
    codepoint = lead;
    return 1;
}

}  // namespace

Locale active_locale() noexcept {
    return g_active_locale.load(std::memory_order_relaxed);
}

void set_active_locale(Locale locale) noexcept {
    if (static_cast<std::size_t>(locale) >= kLocaleCount) locale = Locale::En;
    g_active_locale.store(locale, std::memory_order_relaxed);
}

Locale locale_from_horizon_language(std::int32_t set_language) noexcept {
    // Matches libnx SetLanguage enum values in switch/services/set.h.
    switch (set_language) {
        case 0:  return Locale::Ja;      // SetLanguage_JA
        case 1:  return Locale::En;      // SetLanguage_ENUS
        case 2:  return Locale::Fr;      // SetLanguage_FR
        case 3:  return Locale::De;      // SetLanguage_DE
        case 4:  return Locale::It;      // SetLanguage_IT
        case 5:  return Locale::Es;      // SetLanguage_ES
        case 6:  return Locale::ZhHans;  // SetLanguage_ZHCN
        case 7:  return Locale::Ko;      // SetLanguage_KO
        case 8:  return Locale::Nl;      // SetLanguage_NL
        case 9:  return Locale::PtPt;    // SetLanguage_PT
        case 10: return Locale::Ru;      // SetLanguage_RU
        case 11: return Locale::ZhHant;  // SetLanguage_ZHTW
        case 12: return Locale::En;      // SetLanguage_ENGB
        case 13: return Locale::Fr;      // SetLanguage_FRCA
        case 14: return Locale::Es;      // SetLanguage_ES419
        case 15: return Locale::ZhHans;  // SetLanguage_ZHHANS
        case 16: return Locale::ZhHant;  // SetLanguage_ZHHANT
        case 17: return Locale::PtBr;    // SetLanguage_PTBR
        default: return Locale::En;
    }
}

const char *locale_bcp47(Locale locale) noexcept {
    return kBcp47Codes[locale_index(locale)];
}

const char *tr_cstr(TextKey key, Locale locale) noexcept {
    const auto key_index = static_cast<std::size_t>(key);
    if (key_index >= kTextKeyCount) return "";
    const char *text = (*kTables[locale_index(locale)])[key_index];
    return text != nullptr ? text : kTableEn[key_index];
}

std::string_view tr(TextKey key, Locale locale) noexcept {
    return tr_cstr(key, locale);
}

std::string tr_fmt(TextKey key, std::string_view arg0, Locale locale) {
    return substitute(tr(key, locale), arg0, false, {});
}

std::string tr_fmt(TextKey key, std::string_view arg0, std::string_view arg1,
                   Locale locale) {
    return substitute(tr(key, locale), arg0, true, arg1);
}

std::string format_capture_count(std::size_t count, Locale locale) {
    const std::string n = std::to_string(count);
    switch (locale) {
        case Locale::En:
            return n + (count == 1 ? " capture" : " captures");
        case Locale::Ja:
            return n + "件";
        case Locale::Ko:
            return n + "개";
        case Locale::ZhHans:
            return n + " 项";
        case Locale::ZhHant:
            return n + " 項";
        case Locale::Fr:
            return n + (count == 1 ? " capture" : " captures");
        case Locale::De:
            return n + (count == 1 ? " Aufnahme" : " Aufnahmen");
        case Locale::It:
            return n + (count == 1 ? " elemento" : " elementi");
        case Locale::Es:
            return n + (count == 1 ? " captura" : " capturas");
        case Locale::Nl:
            return n + (count == 1 ? " opname" : " opnamen");
        case Locale::PtPt:
        case Locale::PtBr:
            return n + (count == 1 ? " captura" : " capturas");
        case Locale::Ru: {
            const std::size_t mod10 = count % 10;
            const std::size_t mod100 = count % 100;
            if (mod10 == 1 && mod100 != 11) return n + " снимок";
            if (mod10 >= 2 && mod10 <= 4 && (mod100 < 12 || mod100 > 14)) {
                return n + " снимка";
            }
            return n + " снимков";
        }
        case Locale::Count:
            break;
    }
    return n + (count == 1 ? " capture" : " captures");
}

std::string format_capture_date(int year, int month, int day, int weekday,
                                Locale locale) {
    if (month < 1 || month > 12 || day < 1 || day > 31 ||
        weekday < 0 || weekday > 6) {
        return std::string(tr(TextKey::DateUnknown, locale));
    }
    const std::size_t m = static_cast<std::size_t>(month - 1);
    const std::size_t w = static_cast<std::size_t>(weekday);
    char day_padded[8]{};
    std::snprintf(day_padded, sizeof(day_padded), "%02d", day);
    const std::string y = std::to_string(year);
    const std::string d = std::to_string(day);

    static constexpr std::array<const char *, 7> kWeekEn{
        "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
    static constexpr std::array<const char *, 12> kMonthEn{
        "January", "February", "March", "April", "May", "June",
        "July", "August", "September", "October", "November", "December"};

    static constexpr std::array<const char *, 7> kWeekJa{
        "日", "月", "火", "水", "木", "金", "土"};
    static constexpr std::array<const char *, 7> kWeekKo{
        "일요일", "월요일", "화요일", "수요일", "목요일", "금요일", "토요일"};
    static constexpr std::array<const char *, 7> kWeekZh{
        "星期日", "星期一", "星期二", "星期三", "星期四", "星期五", "星期六"};

    static constexpr std::array<const char *, 7> kWeekFr{
        "dimanche", "lundi", "mardi", "mercredi", "jeudi", "vendredi", "samedi"};
    static constexpr std::array<const char *, 12> kMonthFr{
        "janvier", "février", "mars", "avril", "mai", "juin",
        "juillet", "août", "septembre", "octobre", "novembre", "décembre"};

    static constexpr std::array<const char *, 7> kWeekDe{
        "Sonntag", "Montag", "Dienstag", "Mittwoch", "Donnerstag", "Freitag", "Samstag"};
    static constexpr std::array<const char *, 12> kMonthDe{
        "Januar", "Februar", "März", "April", "Mai", "Juni",
        "Juli", "August", "September", "Oktober", "November", "Dezember"};

    static constexpr std::array<const char *, 7> kWeekIt{
        "domenica", "lunedì", "martedì", "mercoledì", "giovedì", "venerdì", "sabato"};
    static constexpr std::array<const char *, 12> kMonthIt{
        "gennaio", "febbraio", "marzo", "aprile", "maggio", "giugno",
        "luglio", "agosto", "settembre", "ottobre", "novembre", "dicembre"};

    static constexpr std::array<const char *, 7> kWeekEs{
        "domingo", "lunes", "martes", "miércoles", "jueves", "viernes", "sábado"};
    static constexpr std::array<const char *, 12> kMonthEs{
        "enero", "febrero", "marzo", "abril", "mayo", "junio",
        "julio", "agosto", "septiembre", "octubre", "noviembre", "diciembre"};

    static constexpr std::array<const char *, 7> kWeekNl{
        "zondag", "maandag", "dinsdag", "woensdag", "donderdag", "vrijdag", "zaterdag"};
    static constexpr std::array<const char *, 12> kMonthNl{
        "januari", "februari", "maart", "april", "mei", "juni",
        "juli", "augustus", "september", "oktober", "november", "december"};

    static constexpr std::array<const char *, 7> kWeekPt{
        "domingo", "segunda-feira", "terça-feira", "quarta-feira",
        "quinta-feira", "sexta-feira", "sábado"};
    static constexpr std::array<const char *, 12> kMonthPt{
        "janeiro", "fevereiro", "março", "abril", "maio", "junho",
        "julho", "agosto", "setembro", "outubro", "novembro", "dezembro"};

    static constexpr std::array<const char *, 7> kWeekRu{
        "воскресенье", "понедельник", "вторник", "среда",
        "четверг", "пятница", "суббота"};
    static constexpr std::array<const char *, 12> kMonthRuGen{
        "января", "февраля", "марта", "апреля", "мая", "июня",
        "июля", "августа", "сентября", "октября", "ноября", "декабря"};

    switch (locale) {
        case Locale::En:
            return std::string(kWeekEn[w]) + ", " + kMonthEn[m] + " " +
                   day_padded + ", " + y;
        case Locale::Ja:
            return y + "年" + std::to_string(month) + "月" + d + "日 (" +
                   kWeekJa[w] + ")";
        case Locale::Ko:
            return y + "년 " + std::to_string(month) + "월 " + d + "일 " +
                   kWeekKo[w];
        case Locale::ZhHans:
        case Locale::ZhHant:
            return y + "年" + std::to_string(month) + "月" + d + "日 " +
                   kWeekZh[w];
        case Locale::Fr:
            return std::string(kWeekFr[w]) + " " + d + " " + kMonthFr[m] +
                   " " + y;
        case Locale::De:
            return std::string(kWeekDe[w]) + ", " + d + ". " + kMonthDe[m] +
                   " " + y;
        case Locale::It:
            return std::string(kWeekIt[w]) + " " + d + " " + kMonthIt[m] +
                   " " + y;
        case Locale::Es:
            return std::string(kWeekEs[w]) + ", " + d + " de " + kMonthEs[m] +
                   " de " + y;
        case Locale::Nl:
            return std::string(kWeekNl[w]) + " " + d + " " + kMonthNl[m] +
                   " " + y;
        case Locale::PtPt:
        case Locale::PtBr:
            return std::string(kWeekPt[w]) + ", " + d + " de " + kMonthPt[m] +
                   " de " + y;
        case Locale::Ru:
            return std::string(kWeekRu[w]) + ", " + d + " " + kMonthRuGen[m] +
                   " " + y + " г.";
        case Locale::Count:
            break;
    }
    return std::string(kWeekEn[w]) + ", " + kMonthEn[m] + " " + day_padded +
           ", " + y;
}

std::string clip_display_width(std::string_view value, std::size_t max_columns) {
    std::size_t total_width = 0;
    std::size_t offset = 0;
    while (offset < value.size()) {
        std::uint32_t cp = 0;
        const std::size_t bytes = utf8_decode_one(value, offset, cp);
        total_width += is_wide_codepoint(cp) ? 2U : 1U;
        offset += bytes;
    }
    if (total_width <= max_columns) return std::string(value);
    if (max_columns <= 3) return std::string(max_columns, '.');

    const std::size_t prefix_budget = max_columns - 3;
    std::size_t width = 0;
    offset = 0;
    while (offset < value.size()) {
        std::uint32_t cp = 0;
        const std::size_t bytes = utf8_decode_one(value, offset, cp);
        const std::size_t cp_width = is_wide_codepoint(cp) ? 2U : 1U;
        if (width + cp_width > prefix_budget) break;
        width += cp_width;
        offset += bytes;
    }
    std::string clipped(value.substr(0, offset));
    clipped.append("...");
    return clipped;
}

}  // namespace nxgallery
