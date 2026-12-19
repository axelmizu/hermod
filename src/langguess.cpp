#include "langguess.h"

#include <QHash>
#include <QList>
#include <QStringList>

namespace {

QString str(const char *s) { return QString::fromUtf8(s); }

// Short words that are common in a language and rare in its neighbours.
struct Words { const char *code; const char *words; };
const Words latin[] = {
    { "en", "the of and to in is was for with that as on are by it from at his which this be were or an has had have not their but its also they been who more you he she we will can all there about when would one other your what out if up so no do how after may only some these than into" },
    { "de", "der die und das den von zu mit ist des im nicht ein eine als auch auf für sich dem wurde werden einer sind oder wird aus bei nach durch an sie es war ich er hat wie einen zum zur über vor bis nur noch kann aber haben unter um wir ihre seine dass mehr sein" },
    { "fr", "le la les de des et est un une du dans en que qui pour par sur au avec il plus ne pas sont ce aux se son sa ses ou elle été cette être nous vous ont mais comme leur fait deux ans après dont tout ces peut entre aussi sans même je" },
    { "es", "el la los las de que y en un una es por con para del se no su al como más fue lo ha son sus o entre este pero también desde hasta esta cuando muy sin sobre ser ya todo años donde fueron era uno estos tiene dos según parte" },
    { "pt", "o a os as de que e do da em um uma para com não por mais no na dos das se como foi ao ele são seu sua ou ser quando muito há nos já está eu também só pelo pela até isso ela entre era depois sem mesmo aos seus você anos" },
    { "gl", "o a os as de que e do da en un unha para con non por máis no na dos das se como foi ao el son seu súa ou ser cando moi hai nos xa está tamén só polo pola ata isto ela entre era despois sen mesmo aos seus vostede anos galego galicia á pero desde cunha nunha" },
    { "ca", "el la els les de que i en un una és per amb del dels al als no es va ser com més o seu seva van aquest aquesta entre també però des fins quan molt sense sobre són ha han on any anys seus tot pel pels era hi ho d'una" },
    { "it", "il la di che e un una per in con non è del della dei delle si da come anche al alla più sono nel nella o ma lo gli le i ha suo sua essere stato questo questa tra fu dal dalla loro dopo degli ed molto quando già venne anni" },
    { "ro", "și de la în a cu pe din că este nu o un pentru care mai sau au fost prin ce sunt al ale ca lui fi se după dar între această acest ani fiind către doar cel cele cea lor până sale unui unei le" },
    { "nl", "de het een van en in is dat op te zijn met voor niet aan er om ook als bij door maar hij naar uit wordt werd tot over zich deze ze was heeft hebben kan dan meer worden of onder nog jaar wel geen na dit die zij u ons tussen" },
    { "af", "die en van in is het 'n te dat nie vir met op as was om ook sy deur wat by hulle word aan daar sal kan uit hy na maar tot of wees een se baie ons meer oor onder jaar haar toe nog waar hierdie tussen gebruik waarin" },
    { "sv", "och i att det som en på är av för med den till inte har de ett om var från men sig så kan jag ett han under efter eller när vid hade blev år även ut sin finns mot också mellan över skulle vara bara detta denna hon två" },
    { "nb", "og i er på en av for med det som til å den har ikke at et var de fra om ble seg men så kan jeg han etter eller når ved hadde også ut sin mot mellom over skulle være bare dette denne hun to ha noe hva år blant fram" },
    { "da", "og i er på en af for med det som til at den har ikke et var de fra om blev sig men så kan jeg han efter eller når ved havde også ud sin mod mellem over skulle være kun dette denne hun to noget hvad år blandt frem lige meget hvor blevet" },
    { "is", "og í að er á sem til var um við með en ekki það hann hún af því fyrir frá eru þar hefur þá þess eftir eða ári voru þegar þeir verið verða sé einnig eins svo mjög vera hans hafa þau undir milli" },
    { "fi", "ja on ei se että oli joka hän ovat myös kun mutta tai kuin sen hänen mukaan ole sekä sitä vuonna ne jotka jonka ollut siitä noin kanssa jälkeen vain vuoden niin nyt olla olivat josta voi tämä siinä kuitenkin ennen vuotta mitä minä" },
    { "et", "ja on ei see et oli mis ka ta kui aga või selle kes oma tema nii siis pärast aastal kuid olid ning mille seda välja ning üks mida veel mitte ole pole alates kuni poolt juures eesti olnud neid sest väga saab mõne" },
    { "hu", "a az és hogy is nem egy meg volt de ez el csak már mint ki van még vagy ha azt be szerint után között sem majd illetve pedig ezt amely akkor lett fel során által lehet több kell minden nagy így volna amelyek valamint" },
    { "pl", "i w na z do się nie to że jest o od jak po ale za przez dla są był oraz ze co tym może tego jego które być był była który tak już tylko lub także roku przed gdy które jej ich pod między czy aby bardzo" },
    { "cs", "a v na se je že s z do to o i ve k pro jako za po by ale jsou byl které který také jeho od při podle byla jen nebo až už není před když být roku jsem ze která mezi ještě však může jejich pouze kde bylo" },
    { "sk", "a v na sa je že s z do to o i vo k pre ako za po by ale sú bol ktoré ktorý tiež jeho od pri podľa bola len alebo až už nie je pred keď byť roku som zo ktorá medzi ešte však môže ich iba kde bolo" },
    { "sl", "in je v na se da za so z ki pa tudi bil po od kot ne leta bila kar ali pri do lahko iz bolj še ni s bilo med sem že njegov njegova več te tem pred zaradi katerih vendar le ter zelo kateri bili" },
    { "hr", "i je u na se da za su s od koji a kao što o bio iz ne do sa bila nije ili po te godine koja prema koje samo biti ali već nakon između također može zbog tijekom kada još uz više prije sve bilo tko kod" },
    { "lt", "ir yra į kad su iš buvo tai kaip jis nuo už ne per jo apie bet ar dėl prie dar pat taip po iki bei tik jau jos kurie kuri kurių kuris metais metų savo arba turi gali labai be tarp buvusi" },
    { "lv", "un ir ar no uz par kas ka bija tika gadā pēc tas to arī kā bet vai pie tā viņš tās gada līdz tiek nav savu kur vairāk lai kuri kurā ļoti starp bijis tikai pirms tomēr vēl viņa kuru gan" },
    { "sq", "dhe në e të i një me për nga është që si u më ka ai së ishte por nuk edhe janë kjo pas ku tij ose kur nëse gjatë ndër kanë prej se deri ky shumë këto mund vetëm atë saj para" },
    { "tr", "ve bir bu ile de da için olarak olan daha çok gibi en kadar sonra ne ise ya veya değil ancak tarafından olduğu ilk her o göre yılında iki ben sen var yok içinde arasında ki diye ama nasıl şu büyük olur" },
    { "az", "və bir bu ilə də da üçün olan daha çox kimi ən qədər sonra isə ya və ya deyil ancaq tərəfindən olduğu ilk hər o görə ildə iki mən sən var yox içində arasında ki amma necə böyük olur edilmişdir onun olmuşdur həm" },
    { "eu", "eta da du ez bat zen dira hau baina ere izan den duen egin dute bere urtean zuen edo dela bezala baino ziren beste zituen arte ondoren baita hori oso dago diren bi hau hura izeneko euskal dituen" },
    { "id", "yang dan di dari dengan untuk pada adalah ini itu dalam tidak sebagai oleh ke tahun juga akan atau bahwa telah karena dapat lebih ada mereka menjadi secara serta saat setelah antara hanya seperti kami bisa kota sangat tersebut bahasa kepada merupakan" },
    { "ms", "yang dan di dari dengan untuk pada ialah ini itu dalam tidak sebagai oleh ke tahun juga akan atau bahawa telah kerana boleh lebih ada mereka menjadi secara serta semasa selepas antara hanya seperti kami dapat bandar sangat tersebut bahasa kepada merupakan adalah iaitu ia" },
    { "tl", "ang ng sa na mga ay at si ni isang para kay hindi ito nang siya kung mula o niya ko mo pa rin din sila kanyang dahil may kaniyang noong bilang naging tao lahat wala kami natin iyon ako pero ating" },
    { "vi", "và của là có được các một trong cho không người với những này đã từ để năm khi đến về như tại ra cũng vào theo sau nhiều hơn trên đó bị nhà nước phải hai còn bởi sự việc nhất rất" },
};
const Words cyrillic[] = {
    { "ru", "и в не на что с по это он как его к но из у за от так о же для бы было был или была были только также если когда может она они мы после года году при том этого который которые со до есть где" },
    { "uk", "і в не на що з по це він як його до але із у за від так про ж для би було був або була були тільки також якщо коли може вона вони ми після року році при тому цього який які та є де й" },
    { "be", "і ў не на што з па гэта ён як яго да але у за ад так пра ж для бы было быў або была былі толькі таксама калі можа яна яны мы пасля года годзе пры тым гэтага які якія і ёсць дзе" },
    { "bg", "и в не на че с по това той като го към но от за са се до е да ще би било бил или била били само също ако когато може тя те ние след година при този която които със му си" },
    { "sr", "и у не на да с по то он као га ка али из за од се о је су би било био или била били само такође ако када може она они ми после године при том овог који које са до где што" },
};
const Words arabic[] = {
    { "ar", "في من على إلى أن التي الذي هو هي ما لا هذا هذه كان كانت مع عن أو كما بعد قبل بين عام كل ذلك وقد ولم إن حيث تم خلال أكثر غير" },
    { "fa", "در به از که این را با است برای آن یک بود شد می خود تا کرد بر هم نیز یا شده اما سال باشد هر او دارد بین پس های ها شود وی" },
    { "ur", "کے میں کی ہے اور سے کا کو اس نے پر یہ ایک ہیں کہ تھا بھی جو تو نہیں ہو کر تھے وہ ان گیا لیے ساتھ ہی کیا" },
    { "ug", "ۋە بۇ بىر ئۇ بىلەن ئۈچۈن بولۇپ بولغان بولۇش يىلى ئىچىدە ھەم ياكى كېيىن ئارىسىدا ئاساسىي قىلىپ دەپ" },
};
// Hindi and Marathi share their letters.
const Words devanagari[] = {
    { "hi", "के में है की और से का को एक यह पर ने हैं कि इस भी था जो नहीं हो कर गया लिए अपने थे साथ तक या थी वह" },
    { "mr", "आहे आणि या च्या मध्ये हे ते हा ही आहेत व एक होते होता म्हणून नाही किंवा तर केली केले त्यांनी झाला होती असून येथे काही" },
};

struct Family { QHash<QString, QStringList> words; };
template<size_t N> QHash<QString, QStringList> table(const Words (&list)[N])
{
    QHash<QString, QStringList> out;
    for (const Words &w : list) {
        const QStringList words = str(w.words).split(QLatin1Char(' '), Qt::SkipEmptyParts);
        for (const QString &word : words)
            if (!out[word].contains(str(w.code)))
                out[word] += str(w.code);
    }
    return out;
}

// The language whose common words come up most. A word several languages
// share counts less for each. Unsure if few words are known, or two
// languages come out nearly the same.
QString byWords(const QStringList &words, const QHash<QString, QStringList> &known)
{
    QHash<QString, double> score;
    QHash<QString, int> hits;
    for (const QString &word : words) {
        const auto it = known.constFind(word);
        if (it == known.constEnd())
            continue;
        for (const QString &code : *it) {
            score[code] += 1.0 / double(it->size());
            ++hits[code];
        }
    }
    QString best;
    double first = 0, second = 0;
    for (auto it = score.cbegin(); it != score.cend(); ++it) {
        if (it.value() > first) {
            second = first;
            first = it.value();
            best = it.key();
        } else if (it.value() > second) {
            second = it.value();
        }
    }
    if (best.isEmpty() || hits.value(best) < 3 || double(hits.value(best)) < 0.08 * double(words.size()) || first < second * 1.08)
        return QString();
    return best;
}

bool has(const QString &text, const char *letters, int wanted)
{
    const QString set = str(letters);
    int n = 0;
    for (const QChar c : text)
        if (set.contains(c) && ++n >= wanted)
            return true;
    return false;
}

// Simplified or traditional: characters written differently in each.
QString chinese(const QString &text)
{
    static const QString simple = str("这国们来时会对说发为学开关东车书见长门问间电话头点样业实现产动种经济让认识义华处应体网线级组织结构无条风马鸟鱼龙龟爱乐亚欧广厂历压师带应张强录态总战护报担择换据显机权极标样欢气汉满灭灵热爷状独环电画离种称积稳穷类红约级纪纯纳纸细织终绍经结给络绝统维综绿缘编缩网罗");
    static const QString traditional = str("這國們來時會對說發為學開關東車書見長門問間電話頭點樣業實現產動種經濟讓認識義華處應體網線級組織結構無條風馬鳥魚龍龜愛樂亞歐廣廠歷壓師帶應張強錄態總戰護報擔擇換據顯機權極標樣歡氣漢滿滅靈熱爺狀獨環電畫離種稱積穩窮類紅約級紀純納紙細織終紹經結給絡絕統維綜綠緣編縮網羅");
    int s = 0, t = 0;
    for (const QChar c : text) {
        s += simple.contains(c);
        t += traditional.contains(c);
    }
    return t > s ? str("zh-Hant") : str("zh-Hans");
}

} // namespace

QString guessLanguage(const QString &whole)
{
    const QString text = whole.left(6000).toLower().normalized(QString::NormalizationForm_C);
    // The writing first: many are used by one of the languages only.
    QHash<int, int> scripts;
    int letters = 0;
    for (const QChar c : text)
        if (c.isLetter()) {
            ++scripts[int(c.script())];
            ++letters;
        }
    if (letters < 12)
        return QString();
    const auto share = [&](QChar::Script s) { return double(scripts.value(int(s))) / double(letters); };
    if (share(QChar::Script_Hiragana) + share(QChar::Script_Katakana) > 0.12)
        return str("ja");
    if (share(QChar::Script_Hangul) > 0.3)
        return str("ko");
    if (share(QChar::Script_Han) > 0.4)
        return chinese(text);
    struct Own { QChar::Script script; const char *code; };
    for (const Own &own : { Own { QChar::Script_Greek, "el" }, Own { QChar::Script_Hebrew, "he" }, Own { QChar::Script_Thai, "th" },
                            Own { QChar::Script_Bengali, "bn" }, Own { QChar::Script_Gujarati, "gu" }, Own { QChar::Script_Kannada, "kn" },
                            Own { QChar::Script_Malayalam, "ml" }, Own { QChar::Script_Tamil, "ta" }, Own { QChar::Script_Telugu, "te" } })
        if (share(own.script) > 0.5)
            return str(own.code);

    QStringList words;
    QString word;
    for (const QChar c : text + QLatin1Char(' ')) {
        if (c.isLetter() || c.isMark() || ((c == QLatin1Char('\'') || c == QChar(0x2019)) && (word.isEmpty() || word.back().isLetter())))
            word += c == QChar(0x2019) ? QLatin1Char('\'') : c;
        else if (!word.isEmpty()) {
            words += word;
            word.clear();
        }
    }
    if (words.size() < 4)
        return QString();
    if (share(QChar::Script_Cyrillic) > 0.5) {
        // Letters of one language only.
        if (has(text, "ў", 2))
            return str("be");
        if (has(text, "їєґ", 2))
            return str("uk");
        if (has(text, "јљњћђџ", 2))
            return str("sr");
        static const auto known = table(cyrillic);
        return byWords(words, known);
    }
    if (share(QChar::Script_Arabic) > 0.5) {
        if (has(text, "ۋۇۆۈېە", 6))
            return str("ug");
        if (has(text, "ٹڈڑےں", 3))
            return str("ur");
        static const auto known = table(arabic);
        return byWords(words, known);
    }
    if (share(QChar::Script_Devanagari) > 0.5) {
        static const auto known = table(devanagari);
        return byWords(words, known);
    }
    if (share(QChar::Script_Latin) > 0.5) {
        static const auto known = table(latin);
        // Azerbaijani looks like Turkish, but for this letter.
        if (has(text, "ə", 4))
            return str("az");
        return byWords(words, known);
    }
    return QString();
}

QString plainLanguage(const QString &tag)
{
    const QStringList parts = tag.trimmed().toLower().replace(QLatin1Char('_'), QLatin1Char('-')).split(QLatin1Char('-'));
    const QString first = parts.value(0);
    for (const QChar c : first)
        if (c < QLatin1Char('a') || c > QLatin1Char('z'))
            return QString();
    if (first.size() < 2 || first.size() > 3)
        return QString();
    if (first == str("zh") || first == str("yue") || first == str("cmn")) {
        for (const char *t : { "hant", "tw", "hk", "mo" })
            if (parts.mid(1).contains(str(t)))
                return str("zh-Hant");
        return first == str("yue") ? str("zh-Hant") : str("zh-Hans");
    }
    static const QHash<QString, QString> same = {
        { str("no"), str("nb") }, { str("nn"), str("nb") }, { str("iw"), str("he") }, { str("in"), str("id") },
        { str("fil"), str("tl") }, { str("sh"), str("hr") }, { str("jp"), str("ja") }, { str("kr"), str("ko") },
        { str("cn"), str("zh-Hans") }, { str("ua"), str("uk") }, { str("gr"), str("el") }, { str("cz"), str("cs") },
    };
    return same.value(first, first);
}
