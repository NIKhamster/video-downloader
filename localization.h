#pragma once

#include <cwctype>
#include <map>
#include <string>

#ifdef APP_LANG_RU
constexpr bool kIsRussianUi = true;
#else
constexpr bool kIsRussianUi = false;
#endif

constexpr const wchar_t* tr_str(const wchar_t* en, const wchar_t* ru) {
    return kIsRussianUi ? ru : en;
}

#ifndef TR
#define TR(en, ru) tr_str((en), (ru))
#endif

namespace AppLinks {
constexpr const wchar_t* AuthorGitHub = L"https://github.com/NIKhamster";
constexpr const wchar_t* YtDlpReleases = L"https://github.com/yt-dlp/yt-dlp/releases/latest";
constexpr const wchar_t* FfmpegBuilds = L"https://www.gyan.dev/ffmpeg/builds/";
}

namespace AppText {
constexpr const wchar_t* MainWindowTitle =
    TR(L"Video Downloader - Version v1.3", L"Video Downloader - Версия v1.3");

constexpr const wchar_t* UrlPlaceholder = TR(L"Paste link", L"Вставь ссылку");
constexpr const wchar_t* FetchInfoBtn = TR(L"Fetch Info", L"Получить инфо");
constexpr const wchar_t* SourcePrefix = TR(L"SOURCE: ", L"ИСТОЧНИК: ");
constexpr const wchar_t* DefaultSource = TR(L"SOURCE: -", L"ИСТОЧНИК: -");
constexpr const wchar_t* FetchingSource = TR(L"SOURCE: ...", L"ИСТОЧНИК: ...");
constexpr const wchar_t* DefaultTitle = TR(L"Paste a link and click Fetch Info", L"Вставь ссылку и нажми Получить инфо");
constexpr const wchar_t* FetchingTitle = TR(L"Fetching video info", L"Подгрузка данных о видео");
constexpr const wchar_t* FetchingSubtitle = TR(L"Please wait", L"Подожди пару секунд");
constexpr const wchar_t* UntitledVideo = TR(L"Untitled", L"Без названия");
constexpr const wchar_t* AuthorPrefix = TR(L"Author: ", L"Автор: ");
constexpr const wchar_t* DurationPrefix = TR(L"Duration: ", L"Длительность: ");
constexpr const wchar_t* ThumbnailPlaceholder = TR(L"THUMBNAIL", L"ОБЛОЖКА");
constexpr const wchar_t* LinkShort = TR(L"Link", L"Ссылка");
constexpr const wchar_t* EmptyUrlError = TR(L"Paste a link first", L"Сначала вставь ссылку");
constexpr const wchar_t* InvalidUrlError = TR(L"Link not working", L"Ссылка не рабочая");
constexpr const wchar_t* FetchFailedTitle = TR(L"Failed to fetch info", L"Не удалось получить данные");
constexpr const wchar_t* FetchFailedFallback = TR(L"Link not working", L"Ссылка не рабочая");
constexpr const wchar_t* SpotifyUnsupported = TR(L"Spotify is not supported", L"Spotify не поддерживается");
constexpr const wchar_t* UnknownPlatform = TR(L"Unknown", L"Неизвестно");

constexpr const wchar_t* AudioOnlyRadio = TR(L"Audio Only", L"Только звук");
constexpr const wchar_t* VideoAudioRadio = TR(L"Video + Audio", L"Видео со звуком");
constexpr const wchar_t* TrackSingleBtn = TR(L"Track", L"Дорожка");
constexpr const wchar_t* TracksMultiBtn = TR(L"Tracks", L"Дорожки");
constexpr const wchar_t* AudioFormatLbl = TR(L"Audio Format", L"Формат звука");
constexpr const wchar_t* AudioQualityLbl = TR(L"Audio Quality", L"Качество звука");
constexpr const wchar_t* VideoFormatLbl = TR(L"Video Format", L"Формат видео");
constexpr const wchar_t* VideoQualityLbl = TR(L"Resolution", L"Разрешение");
constexpr const wchar_t* BestAudioQuality = TR(L"Best Quality", L"Лучшее качество");
constexpr const wchar_t* BestVideoQuality = TR(L"Best with Audio", L"Лучшее со звуком");
constexpr const wchar_t* BestShort = TR(L"Best", L"Лучшее");

constexpr const wchar_t* BrowseFolderBtn = TR(L"Browse", L"Папка");
constexpr const wchar_t* OpenFolderBtn = TR(L"Open", L"Открыть");
constexpr const wchar_t* BrowseDialogTitle = TR(L"Select Output Folder", L"Выбери папку для сохранения");
constexpr const wchar_t* AddToQueueBtn = TR(L"Download", L"Скачать");
constexpr const wchar_t* AddAnotherBtn = TR(L"Add Task", L"Добавить ещё");

constexpr const wchar_t* QueueHeaderPrefix = TR(L"DOWNLOADS (", L"ЗАГРУЗКИ (");
constexpr const wchar_t* QueueEmptyText = TR(
    L"No active or finished tasks yet",
    L"Пока пусто - вставь ссылку справа и нажми Получить инфо"
);
constexpr const wchar_t* KindAudio = TR(L"AUDIO", L"ЗВУК");
constexpr const wchar_t* KindVideo = TR(L"VIDEO", L"ВИДЕО");
constexpr const wchar_t* TracksCountSuffix = TR(L" tracks", L" дор.");
constexpr const wchar_t* QueuedStatus = TR(L"Starting", L"Запускается");
constexpr const wchar_t* StartingStatus = TR(L"Downloading", L"Загрузка");
constexpr const wchar_t* DoneStatusPrefix = TR(L"Done: ", L"Готово: ");
constexpr const wchar_t* DownloadFailedStatus = TR(L"Download failed", L"Ошибка загрузки");
constexpr const wchar_t* PipeErrorStatus = TR(L"Failed to create pipe", L"Ошибка создания канала вывода");
constexpr const wchar_t* YtdlpStartErrorStatus = TR(L"Failed to start yt-dlp.exe", L"Не удалось запустить yt-dlp.exe");

constexpr const wchar_t* TrackPickerTitle = TR(L"Select Tracks / Language", L"Выбор дорожек и языка");
constexpr const wchar_t* TrackPickerHeader = TR(L"Choose Audio Tracks", L"Выбери дорожки");
constexpr const wchar_t* DefaultAutoTrack = TR(L"Default / Auto", L"По умолчанию / Авто");
constexpr const wchar_t* SelectedPrefix = TR(L"Selected: ", L"Выбрано: ");
constexpr const wchar_t* MultiMkvSuffix = TR(L" tracks -> MKV only", L" дор. -> только MKV");
constexpr const wchar_t* SelectedDefaultAuto = TR(L"Selected: Default / Auto", L"Выбрано: По умолчанию / Авто");
constexpr const wchar_t* ApplySelectionBtn = TR(L"Apply Selection", L"Применить выбор");
constexpr const wchar_t* SelectedTrackTipPrefix = TR(L"Selected track: ", L"Выбранная дорожка: ");
constexpr const wchar_t* SelectedTracksTipPrefix = TR(L"Selected tracks: ", L"Выбранные дорожки: ");

constexpr const wchar_t* TaskDetailsTitle = TR(L"Download Details", L"Информация о загрузке");
constexpr const wchar_t* NoThumbnailText = TR(L"No Thumbnail", L"Нет превью");
constexpr const wchar_t* SaveToPrefix = TR(L"Save to: ", L"Куда сохранять: ");
constexpr const wchar_t* TracksFieldPrefix = TR(L"Tracks: ", L"Дорожки: ");
constexpr const wchar_t* FormatFieldPrefix = TR(L"Format: ", L"Формат: ");
constexpr const wchar_t* ByPrefix = TR(L"By ", L"От ");
}

inline std::wstring lang_to_lower_w(std::wstring s) {
    for (wchar_t& c : s) {
        c = static_cast<wchar_t>(std::towlower(c));
    }
    return s;
}

inline std::wstring lang_trim_w(const std::wstring& s) {
    size_t b = 0;
    while (b < s.size() && std::iswspace(s[b])) ++b;
    size_t e = s.size();
    while (e > b && std::iswspace(s[e - 1])) --e;
    return s.substr(b, e - b);
}

inline std::wstring to_iso639_2_lang(const std::wstring& rawCode) {
    std::wstring low = lang_to_lower_w(lang_trim_w(rawCode));
    if (low.empty()) return L"";

    if (low == L"zh-hant" || low == L"zh-tw" || low == L"zh-hk" || low == L"zh-mo" || low == L"yue") {
        return L"zho";
    }
    if (low.rfind(L"zh", 0) == 0) {
        return L"zho";
    }

    size_t sepPos = low.find_first_of(L"-_");
    std::wstring base = (sepPos != std::wstring::npos) ? low.substr(0, sepPos) : low;

    if (base.size() == 3 && std::iswalpha(base[0]) && std::iswalpha(base[1]) && std::iswalpha(base[2])) {
        return base;
    }

    static const std::map<std::wstring, const wchar_t*> kLangMap = {
        {L"aa", L"aar"}, {L"ab", L"abk"}, {L"ae", L"ave"}, {L"af", L"afr"},
        {L"ak", L"aka"}, {L"am", L"amh"}, {L"an", L"arg"}, {L"ar", L"ara"},
        {L"as", L"asm"}, {L"av", L"ava"}, {L"ay", L"aym"}, {L"az", L"aze"},
        {L"ba", L"bak"}, {L"be", L"bel"}, {L"bg", L"bul"}, {L"bh", L"bih"},
        {L"bi", L"bis"}, {L"bm", L"bam"}, {L"bn", L"ben"}, {L"bo", L"bod"},
        {L"br", L"bre"}, {L"bs", L"bos"}, {L"ca", L"cat"}, {L"ce", L"che"},
        {L"ch", L"cha"}, {L"co", L"cos"}, {L"cr", L"cre"}, {L"cs", L"ces"},
        {L"cu", L"chu"}, {L"cv", L"chv"}, {L"cy", L"cym"}, {L"da", L"dan"},
        {L"de", L"deu"}, {L"dv", L"div"}, {L"dz", L"dzo"}, {L"ee", L"ewe"},
        {L"el", L"ell"}, {L"en", L"eng"}, {L"eo", L"epo"}, {L"es", L"spa"},
        {L"et", L"est"}, {L"eu", L"eus"}, {L"fa", L"fas"}, {L"ff", L"ful"},
        {L"fi", L"fin"}, {L"fj", L"fij"}, {L"fo", L"fao"}, {L"fr", L"fra"},
        {L"fy", L"fry"}, {L"ga", L"gle"}, {L"gd", L"gla"}, {L"gl", L"glg"},
        {L"gn", L"grn"}, {L"gu", L"guj"}, {L"gv", L"glv"}, {L"ha", L"hau"},
        {L"he", L"heb"}, {L"hi", L"hin"}, {L"ho", L"hmo"}, {L"hr", L"hrv"},
        {L"ht", L"hat"}, {L"hu", L"hun"}, {L"hy", L"hye"}, {L"hz", L"her"},
        {L"ia", L"ina"}, {L"id", L"ind"}, {L"ie", L"ile"}, {L"ig", L"ibo"},
        {L"ii", L"iii"}, {L"ik", L"ipk"}, {L"io", L"ido"}, {L"is", L"isl"},
        {L"it", L"ita"}, {L"iu", L"iku"}, {L"ja", L"jpn"}, {L"jv", L"jav"},
        {L"ka", L"kat"}, {L"kg", L"kon"}, {L"ki", L"kik"}, {L"kj", L"kua"},
        {L"kk", L"kaz"}, {L"kl", L"kal"}, {L"km", L"khm"}, {L"kn", L"kan"},
        {L"ko", L"kor"}, {L"kr", L"kau"}, {L"ks", L"kas"}, {L"ku", L"kur"},
        {L"kv", L"kom"}, {L"kw", L"cor"}, {L"ky", L"kir"}, {L"la", L"lat"},
        {L"lb", L"ltz"}, {L"lg", L"lug"}, {L"li", L"lim"}, {L"ln", L"lin"},
        {L"lo", L"lao"}, {L"lt", L"lit"}, {L"lu", L"lub"}, {L"lv", L"lav"},
        {L"mg", L"mlg"}, {L"mh", L"mah"}, {L"mi", L"mri"}, {L"mk", L"mkd"},
        {L"ml", L"mal"}, {L"mn", L"mon"}, {L"mr", L"mar"}, {L"ms", L"msa"},
        {L"mt", L"mlt"}, {L"my", L"mya"}, {L"na", L"nau"}, {L"nb", L"nob"},
        {L"nd", L"nde"}, {L"ne", L"nep"}, {L"ng", L"ndo"}, {L"nl", L"nld"},
        {L"nn", L"nno"}, {L"no", L"nor"}, {L"nr", L"nbl"}, {L"nv", L"nav"},
        {L"ny", L"nya"}, {L"oc", L"oci"}, {L"oj", L"oji"}, {L"om", L"orm"},
        {L"or", L"ori"}, {L"os", L"oss"}, {L"pa", L"pan"}, {L"pi", L"pli"},
        {L"pl", L"pol"}, {L"ps", L"pus"}, {L"pt", L"por"}, {L"qu", L"que"},
        {L"rm", L"roh"}, {L"rn", L"run"}, {L"ro", L"ron"}, {L"ru", L"rus"},
        {L"rw", L"kin"}, {L"sa", L"san"}, {L"sc", L"srd"}, {L"sd", L"snd"},
        {L"se", L"sme"}, {L"sg", L"sag"}, {L"si", L"sin"}, {L"sk", L"slk"},
        {L"sl", L"slv"}, {L"sm", L"smo"}, {L"sn", L"sna"}, {L"so", L"som"},
        {L"sq", L"sqi"}, {L"sr", L"srp"}, {L"ss", L"ssw"}, {L"st", L"sot"},
        {L"su", L"sun"}, {L"sv", L"swe"}, {L"sw", L"swa"}, {L"ta", L"tam"},
        {L"te", L"tel"}, {L"tg", L"tgk"}, {L"th", L"tha"}, {L"ti", L"tir"},
        {L"tk", L"tuk"}, {L"tl", L"tgl"}, {L"tn", L"tsn"}, {L"to", L"ton"},
        {L"tr", L"tur"}, {L"ts", L"tso"}, {L"tt", L"tat"}, {L"tw", L"twi"},
        {L"ty", L"tah"}, {L"ug", L"uig"}, {L"uk", L"ukr"}, {L"ur", L"urd"},
        {L"uz", L"uzb"}, {L"ve", L"ven"}, {L"vi", L"vie"}, {L"vo", L"vol"},
        {L"wa", L"wln"}, {L"wo", L"wol"}, {L"xh", L"xho"}, {L"yi", L"yid"},
        {L"yo", L"yor"}, {L"za", L"zha"}, {L"zh", L"zho"}, {L"zu", L"zul"}
    };

    auto it = kLangMap.find(base);
    if (it != kLangMap.end()) return it->second;
    return base;
}

inline std::wstring lookup_language_display_name(const std::wstring& rawCode, bool ruUi = kIsRussianUi) {
    std::wstring low = lang_to_lower_w(lang_trim_w(rawCode));
    if (low.empty() || low == L"none" || low == L"und" || low == L"unknown") return L"";

    if (low == L"zh-hant" || low == L"zh-tw" || low == L"zh-hk" || low == L"zh-mo") {
        return ruUi ? L"Китайский (традиционный)" : L"Chinese (Traditional)";
    }
    if (low == L"zh-hans" || low == L"zh-cn" || low == L"zh-sg") {
        return ruUi ? L"Китайский (упрощённый)" : L"Chinese (Simplified)";
    }
    if (low == L"yue") {
        return ruUi ? L"Кантонский" : L"Cantonese";
    }
    if (low == L"pt-br") {
        return ruUi ? L"Португальский (Бразилия)" : L"Portuguese (Brazil)";
    }
    if (low == L"pt-pt") {
        return ruUi ? L"Португальский (Португалия)" : L"Portuguese (Portugal)";
    }
    if (low == L"es-419" || low == L"es-mx" || low == L"es-us") {
        return ruUi ? L"Испанский (Латинская Америка)" : L"Spanish (Latin America)";
    }
    if (low == L"en-gb" || low == L"en-uk") {
        return ruUi ? L"Английский (Великобритания)" : L"English (UK)";
    }
    if (low == L"en-us") {
        return ruUi ? L"Английский (США)" : L"English (US)";
    }
    if (low == L"fr-ca") {
        return ruUi ? L"Французский (Канада)" : L"French (Canada)";
    }

    size_t sepPos = low.find_first_of(L"-_");
    std::wstring base = (sepPos != std::wstring::npos) ? low.substr(0, sepPos) : low;

    struct LangNamePair {
        const wchar_t* en;
        const wchar_t* ru;
    };

    static const std::map<std::wstring, LangNamePair> kNames = {
        {L"aa", {L"Afar", L"Афарский"}},
        {L"ab", {L"Abkhazian", L"Абхазский"}},
        {L"ae", {L"Avestan", L"Авестийский"}},
        {L"af", {L"Afrikaans", L"Африкаанс"}},
        {L"ak", {L"Akan", L"Акан"}},
        {L"am", {L"Amharic", L"Амхарский"}},
        {L"an", {L"Aragonese", L"Арагонский"}},
        {L"ar", {L"Arabic", L"Арабский"}},
        {L"as", {L"Assamese", L"Ассамский"}},
        {L"av", {L"Avaric", L"Аварский"}},
        {L"ay", {L"Aymara", L"Аймара"}},
        {L"az", {L"Azerbaijani", L"Азербайджанский"}},
        {L"ba", {L"Bashkir", L"Башкирский"}},
        {L"be", {L"Belarusian", L"Белорусский"}},
        {L"bg", {L"Bulgarian", L"Болгарский"}},
        {L"bh", {L"Bihari", L"Бихарский"}},
        {L"bi", {L"Bislama", L"Бислама"}},
        {L"bm", {L"Bambara", L"Бамана"}},
        {L"bn", {L"Bangla", L"Бенгальский"}},
        {L"bo", {L"Tibetan", L"Тибетский"}},
        {L"br", {L"Breton", L"Бретонский"}},
        {L"bs", {L"Bosnian", L"Боснийский"}},
        {L"ca", {L"Catalan", L"Каталанский"}},
        {L"ce", {L"Chechen", L"Чеченский"}},
        {L"ch", {L"Chamorro", L"Чаморро"}},
        {L"co", {L"Corsican", L"Корсиканский"}},
        {L"cr", {L"Cree", L"Кри"}},
        {L"cs", {L"Czech", L"Чешский"}},
        {L"cu", {L"Church Slavic", L"Церковнославянский"}},
        {L"cv", {L"Chuvash", L"Чувашский"}},
        {L"cy", {L"Welsh", L"Валлийский"}},
        {L"da", {L"Danish", L"Датский"}},
        {L"de", {L"German", L"Немецкий"}},
        {L"dv", {L"Divehi", L"Мальдивский"}},
        {L"dz", {L"Dzongkha", L"Дзонг-кэ"}},
        {L"ee", {L"Ewe", L"Эве"}},
        {L"el", {L"Greek", L"Греческий"}},
        {L"en", {L"English", L"Английский"}},
        {L"eo", {L"Esperanto", L"Эсперанто"}},
        {L"es", {L"Spanish", L"Испанский"}},
        {L"et", {L"Estonian", L"Эстонский"}},
        {L"eu", {L"Basque", L"Баскский"}},
        {L"fa", {L"Persian", L"Персидский"}},
        {L"ff", {L"Fulah", L"Фулах"}},
        {L"fi", {L"Finnish", L"Финский"}},
        {L"fj", {L"Fijian", L"Фиджи"}},
        {L"fo", {L"Faroese", L"Фарерский"}},
        {L"fr", {L"French", L"Французский"}},
        {L"fy", {L"Western Frisian", L"Западнофризский"}},
        {L"ga", {L"Irish", L"Ирландский"}},
        {L"gd", {L"Scottish Gaelic", L"Гэльский"}},
        {L"gl", {L"Galician", L"Галисийский"}},
        {L"gn", {L"Guarani", L"Гуарани"}},
        {L"gu", {L"Gujarati", L"Гуджарати"}},
        {L"gv", {L"Manx", L"Мэнский"}},
        {L"ha", {L"Hausa", L"Хауса"}},
        {L"he", {L"Hebrew", L"Иврит"}},
        {L"hi", {L"Hindi", L"Хинди"}},
        {L"ho", {L"Hiri Motu", L"Хиримоту"}},
        {L"hr", {L"Croatian", L"Хорватский"}},
        {L"ht", {L"Haitian Creole", L"Гаитянский"}},
        {L"hu", {L"Hungarian", L"Венгерский"}},
        {L"hy", {L"Armenian", L"Армянский"}},
        {L"hz", {L"Herero", L"Гереро"}},
        {L"ia", {L"Interlingua", L"Интерлингва"}},
        {L"id", {L"Indonesian", L"Индонезийский"}},
        {L"ie", {L"Interlingue", L"Интерлингве"}},
        {L"ig", {L"Igbo", L"Игбо"}},
        {L"ii", {L"Sichuan Yi", L"Носу"}},
        {L"ik", {L"Inupiaq", L"Инупиак"}},
        {L"io", {L"Ido", L"Идо"}},
        {L"is", {L"Icelandic", L"Исландский"}},
        {L"it", {L"Italian", L"Итальянский"}},
        {L"iu", {L"Inuktitut", L"Инуктитут"}},
        {L"ja", {L"Japanese", L"Японский"}},
        {L"jv", {L"Javanese", L"Яванский"}},
        {L"ka", {L"Georgian", L"Грузинский"}},
        {L"kg", {L"Kongo", L"Конго"}},
        {L"ki", {L"Kikuyu", L"Кикуйю"}},
        {L"kj", {L"Kuanyama", L"Киньяма"}},
        {L"kk", {L"Kazakh", L"Казахский"}},
        {L"kl", {L"Kalaallisut", L"Гренландский"}},
        {L"km", {L"Khmer", L"Кхмерский"}},
        {L"kn", {L"Kannada", L"Каннада"}},
        {L"ko", {L"Korean", L"Корейский"}},
        {L"kr", {L"Kanuri", L"Канури"}},
        {L"ks", {L"Kashmiri", L"Кашмири"}},
        {L"ku", {L"Kurdish", L"Курдский"}},
        {L"kv", {L"Komi", L"Коми"}},
        {L"kw", {L"Cornish", L"Корнский"}},
        {L"ky", {L"Kyrgyz", L"Киргизский"}},
        {L"la", {L"Latin", L"Латинский"}},
        {L"lb", {L"Luxembourgish", L"Люксембургский"}},
        {L"lg", {L"Ganda", L"Ганда"}},
        {L"li", {L"Limburgish", L"Лимбургский"}},
        {L"ln", {L"Lingala", L"Лингала"}},
        {L"lo", {L"Lao", L"Лаосский"}},
        {L"lt", {L"Lithuanian", L"Литовский"}},
        {L"lu", {L"Luba-Katanga", L"Луба-катанга"}},
        {L"lv", {L"Latvian", L"Латышский"}},
        {L"mg", {L"Malagasy", L"Малагасийский"}},
        {L"mh", {L"Marshallese", L"Маршалльский"}},
        {L"mi", {L"Maori", L"Маори"}},
        {L"mk", {L"Macedonian", L"Македонский"}},
        {L"ml", {L"Malayalam", L"Малаялам"}},
        {L"mn", {L"Mongolian", L"Монгольский"}},
        {L"mr", {L"Marathi", L"Маратхи"}},
        {L"ms", {L"Malay", L"Малайский"}},
        {L"mt", {L"Maltese", L"Мальтийский"}},
        {L"my", {L"Burmese", L"Бирманский"}},
        {L"na", {L"Nauru", L"Науру"}},
        {L"nb", {L"Norwegian Bokmal", L"Норвежский букмол"}},
        {L"nd", {L"North Ndebele", L"Северный ндебеле"}},
        {L"ne", {L"Nepali", L"Непальский"}},
        {L"ng", {L"Ndonga", L"Ндонга"}},
        {L"nl", {L"Dutch", L"Нидерландский"}},
        {L"nn", {L"Norwegian Nynorsk", L"Новонорвежский"}},
        {L"no", {L"Norwegian", L"Норвежский"}},
        {L"nr", {L"South Ndebele", L"Южный ндебеле"}},
        {L"nv", {L"Navajo", L"Навахо"}},
        {L"ny", {L"Nyanja", L"Ньянджа"}},
        {L"oc", {L"Occitan", L"Окситанский"}},
        {L"oj", {L"Ojibwa", L"Оджибва"}},
        {L"om", {L"Oromo", L"Оромо"}},
        {L"or", {L"Odia", L"Ория"}},
        {L"os", {L"Ossetic", L"Осетинский"}},
        {L"pa", {L"Punjabi", L"Панджаби"}},
        {L"pi", {L"Pali", L"Пали"}},
        {L"pl", {L"Polish", L"Польский"}},
        {L"ps", {L"Pashto", L"Пушту"}},
        {L"pt", {L"Portuguese", L"Португальский"}},
        {L"qu", {L"Quechua", L"Кечуа"}},
        {L"rm", {L"Romansh", L"Ретороманский"}},
        {L"rn", {L"Rundi", L"Рунди"}},
        {L"ro", {L"Romanian", L"Румынский"}},
        {L"ru", {L"Russian", L"Русский"}},
        {L"rw", {L"Kinyarwanda", L"Киньяруанда"}},
        {L"sa", {L"Sanskrit", L"Санскрит"}},
        {L"sc", {L"Sardinian", L"Сардинский"}},
        {L"sd", {L"Sindhi", L"Синдхи"}},
        {L"se", {L"Northern Sami", L"Северносаамский"}},
        {L"sg", {L"Sango", L"Санго"}},
        {L"si", {L"Sinhala", L"Сингальский"}},
        {L"sk", {L"Slovak", L"Словацкий"}},
        {L"sl", {L"Slovenian", L"Словенский"}},
        {L"sm", {L"Samoan", L"Самоанский"}},
        {L"sn", {L"Shona", L"Шона"}},
        {L"so", {L"Somali", L"Сомали"}},
        {L"sq", {L"Albanian", L"Албанский"}},
        {L"sr", {L"Serbian", L"Сербский"}},
        {L"ss", {L"Swati", L"Свази"}},
        {L"st", {L"Southern Sotho", L"Южный сото"}},
        {L"su", {L"Sundanese", L"Сунданский"}},
        {L"sv", {L"Swedish", L"Шведский"}},
        {L"sw", {L"Swahili", L"Суахили"}},
        {L"ta", {L"Tamil", L"Тамильский"}},
        {L"te", {L"Telugu", L"Телугу"}},
        {L"tg", {L"Tajik", L"Таджикский"}},
        {L"th", {L"Thai", L"Тайский"}},
        {L"ti", {L"Tigrinya", L"Тигринья"}},
        {L"tk", {L"Turkmen", L"Туркменский"}},
        {L"tl", {L"Tagalog", L"Тагальский"}},
        {L"tn", {L"Tswana", L"Тсвана"}},
        {L"to", {L"Tongan", L"Тонганский"}},
        {L"tr", {L"Turkish", L"Турецкий"}},
        {L"ts", {L"Tsonga", L"Тсонга"}},
        {L"tt", {L"Tatar", L"Татарский"}},
        {L"tw", {L"Twi", L"Тви"}},
        {L"ty", {L"Tahitian", L"Таитянский"}},
        {L"ug", {L"Uyghur", L"Уйгурский"}},
        {L"uk", {L"Ukrainian", L"Украинский"}},
        {L"ur", {L"Urdu", L"Урду"}},
        {L"uz", {L"Uzbek", L"Узбекский"}},
        {L"ve", {L"Venda", L"Венда"}},
        {L"vi", {L"Vietnamese", L"Вьетнамский"}},
        {L"vo", {L"Volapuk", L"Волапюк"}},
        {L"wa", {L"Walloon", L"Валлонский"}},
        {L"wo", {L"Wolof", L"Волоф"}},
        {L"xh", {L"Xhosa", L"Коса"}},
        {L"yi", {L"Yiddish", L"Идиш"}},
        {L"yo", {L"Yoruba", L"Йоруба"}},
        {L"za", {L"Zhuang", L"Чжуанский"}},
        {L"zh", {L"Chinese", L"Китайский"}},
        {L"zu", {L"Zulu", L"Зулу"}},
        {L"eng", {L"English", L"Английский"}},
        {L"rus", {L"Russian", L"Русский"}},
        {L"deu", {L"German", L"Немецкий"}},
        {L"ger", {L"German", L"Немецкий"}},
        {L"fra", {L"French", L"Французский"}},
        {L"fre", {L"French", L"Французский"}},
        {L"spa", {L"Spanish", L"Испанский"}},
        {L"ita", {L"Italian", L"Итальянский"}},
        {L"por", {L"Portuguese", L"Португальский"}},
        {L"jpn", {L"Japanese", L"Японский"}},
        {L"kor", {L"Korean", L"Корейский"}},
        {L"zho", {L"Chinese", L"Китайский"}},
        {L"chi", {L"Chinese", L"Китайский"}},
        {L"ara", {L"Arabic", L"Арабский"}},
        {L"hin", {L"Hindi", L"Хинди"}},
        {L"ben", {L"Bangla", L"Бенгальский"}},
        {L"ukr", {L"Ukrainian", L"Украинский"}},
        {L"pol", {L"Polish", L"Польский"}},
        {L"tur", {L"Turkish", L"Турецкий"}},
        {L"vie", {L"Vietnamese", L"Вьетнамский"}},
        {L"tha", {L"Thai", L"Тайский"}},
        {L"ind", {L"Indonesian", L"Индонезийский"}},
        {L"nld", {L"Dutch", L"Нидерландский"}},
        {L"dut", {L"Dutch", L"Нидерландский"}},
        {L"swe", {L"Swedish", L"Шведский"}},
        {L"ces", {L"Czech", L"Чешский"}},
        {L"cze", {L"Czech", L"Чешский"}},
        {L"ron", {L"Romanian", L"Румынский"}},
        {L"rum", {L"Romanian", L"Румынский"}},
        {L"hun", {L"Hungarian", L"Венгерский"}},
        {L"ell", {L"Greek", L"Греческий"}},
        {L"gre", {L"Greek", L"Греческий"}},
        {L"heb", {L"Hebrew", L"Иврит"}},
        {L"fas", {L"Persian", L"Персидский"}},
        {L"per", {L"Persian", L"Персидский"}},
        {L"kaz", {L"Kazakh", L"Казахский"}},
        {L"bel", {L"Belarusian", L"Белорусский"}},
        {L"uzb", {L"Uzbek", L"Узбекский"}},
        {L"aze", {L"Azerbaijani", L"Азербайджанский"}},
        {L"kat", {L"Georgian", L"Грузинский"}},
        {L"geo", {L"Georgian", L"Грузинский"}},
        {L"hye", {L"Armenian", L"Армянский"}},
        {L"arm", {L"Armenian", L"Армянский"}},
        {L"fil", {L"Filipino", L"Филиппинский"}},
        {L"cmn", {L"Mandarin Chinese", L"Китайский (мандарин)"}}
    };

    auto it = kNames.find(base);
    if (it != kNames.end()) {
        return ruUi ? it->second.ru : it->second.en;
    }
    return rawCode;
}