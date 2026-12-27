package org.vpinball.app

import android.content.Context
import android.net.Uri
import androidx.browser.customtabs.CustomTabsIntent
import java.io.File
import kotlin.math.max
import kotlin.math.min
import kotlin.math.roundToInt
import org.vpinball.app.jni.VPinballDisplayText

object BuildInfo {
    const val PROVENANCE = "Official app from the vpinball project"

    val version: String
        get() = VPinballManager.getVersionString()
}

enum class Link(val url: String) {
    DOCS("https://github.com/vpinball/vpinball/blob/master/docs/Mobile.md"),
    TROUBLESHOOTING("https://github.com/vpinball/vpinball/blob/master/docs/Mobile.md#troubleshooting"),
    DISCORD("https://discord.com/channels/652274650524418078/1323445406524248090"),
    LICENSES("https://github.com/vpinball/vpinball/blob/master/LICENSE"),
    ZEDMDOS("https://github.com/PPUC/zedmdos"),
    VPINBALL("https://github.com/vpinball/vpinball"),
    PINMAME("https://github.com/vpinball/pinmame"),
    LIBALTSOUND("https://github.com/vpinball/libaltsound"),
    LIBDMDUTIL("https://github.com/vpinball/libdmdutil"),
    LIBZEDMD("https://github.com/PPUC/libzedmd"),
    LIBSERUM("https://github.com/PPUC/libserum"),
    LIBDOF("https://github.com/vpinball/libdof"),
    LIBVNI("https://github.com/PPUC/libvni"),
    LIBWINEVBS("https://github.com/vpinball/libwinevbs"),
    THIRDPARTY("https://github.com/vpinball/vpinball/blob/master/third-party/README.md");

    fun open(context: Context) {
        val intent = CustomTabsIntent.Builder().build()
        intent.launchUrl(context, Uri.parse(url))
    }
}

enum class Credit(val displayName: String, val authors: String? = null, val link: Link? = null) {
    VPINBALL(
        "Visual Pinball",
        "toxieainc, vbousquet, fuzzelhjb, jsm174, francisdb, c-f-h, bcd, cupidsf, gitfool, djrobx, brandrew2, mjrgh, koadic76, Le-Syl21, superhac, shagendo, CraftedCart, Nicals, dcbenji, horseyhorsey, kara2010, snail_gary, cwick, SPD13, evilwraith, Matthias Buecher, baxelrod-bdai, claytgreene, YellowLabrador, JockeJarre, markmon, mkalkbrenner, BRoadifer, dekay, freezy, hughfitzgerald, nkissebe, ScaryG, WildCoder, andremichi, Chickenzilla, jayadelson, latsao, ntleverenz, omigeot, Pyrrvs, RandyDavis2000, RockfordRoe, WizardsHat, Wylted1, Billiam, CapitaineSheridan, colas-sebastien, cschmidtpxc, droscoe, dynajoe, garybrowndev, hamidzr, Herschel, jermatic1, joni999, kaicherry, KutsuyaYuki, LeHaine, manofwar32, mcragun, NginxL, nicolaspr56, poiuyterry, qinghao1, ravarcade, surtarso, teamsuperpanda, Yuki, rothbauerw, scott3n2",
        Link.VPINBALL,
    ),
    PINMAME(
        "PinMAME",
        "toxieainc, volkenborn, Steve Ellenoff, bcd, Tom Haukap, wpcmame, Matthias Buecher, vbousquet, gerwout, jsm174, mkalkbrenner, Le-Syl21, droscoe, djrobx, tomlogic, Thomas Behrens, bontango, mjrgh, Oliver Kaegi, whaslbeck, syllebra, JockeJarre, evilwraith, gitfool, BRoadifer, francisdb, gstellenberg, Randall Perlow, freezy, jayadelson, Netsplits, bhitney, gnulnulf, Disservin, Mark Sunnucks, mattwalsh, qinghao1, Samasaur1, coryaltheide, diego-link-eggy, Herschel, joni999, kara2010, noflip95, Pavel Sereda, SPD13, uid68989, hughfitzgerald",
        Link.PINMAME,
    ),
    LIBALTSOUND("libaltsound", "jsm174, toxieainc, mkalkbrenner, Le-Syl21, freezy, francisdb, gitfool", Link.LIBALTSOUND),
    LIBDMDUTIL("libdmdutil", "mkalkbrenner, jsm174, toxieainc, Al Linke, bartdesign, djrobx, francisdb, PastorL69", Link.LIBDMDUTIL),
    LIBZEDMD("libzedmd", "mkalkbrenner, jsm174, zesinger, PastorL69, bartdesign, Cpasjuste", Link.LIBZEDMD),
    LIBSERUM("libserum", "mkalkbrenner, zesinger, pinballpower, jsm174, PastorL69, vbousquet, toxieainc", Link.LIBSERUM),
    LIBDOF(
        "libdof",
        "jsm174, freezy, dynajoe, philipellisis, superhac, christiancoleman, dejaloomer, dekay, kbvandergriffjr, patsoffice, bhitney, lechable472-cloud, SPD13",
        Link.LIBDOF,
    ),
    LIBVNI("libvni", "jsm174, mkalkbrenner, djrobx", Link.LIBVNI),
    LIBWINEVBS("libwinevbs", "jsm174, toxieainc, francisdb, vitlav, gitfool", Link.LIBWINEVBS),
    OTHER("Other third party libraries", link = Link.THIRDPARTY),
    ARTWORK("Artwork", "smillard316 (Table placeholder), adam.co (App icon enhancements), twostraws (Shimmer shader)"),
}

enum class TableGridSize(val value: Int) {
    SMALL(0),
    MEDIUM(1),
    LARGE(2);

    fun columns(width: Float, height: Float, spacing: Float, aspect: Float): Int {
        val (minimum, cardWidth, heightFraction) =
            when (this) {
                SMALL -> Triple(4, 100f, 0.5f)
                MEDIUM -> Triple(3, 150f, 0.66f)
                LARGE -> Triple(2, 225f, 0.9f)
            }
        val target = min(cardWidth, height * heightFraction * aspect)
        if (width <= 0f || target <= 0f) return minimum
        return max(minimum, ((width + spacing) / (target + spacing)).roundToInt())
    }

    companion object {
        fun fromInt(value: Int): TableGridSize = entries.firstOrNull { it.value == value } ?: MEDIUM
    }
}

enum class AppAppearance(val value: Int, override val text: String) : VPinballDisplayText {
    DARK(0, "Dark"),
    LIGHT(1, "Light"),
    SYSTEM(2, "System");

    companion object {
        fun fromInt(value: Int): AppAppearance = entries.firstOrNull { it.value == value } ?: DARK
    }
}

enum class TableListSortOrder(val value: Int) {
    A_Z(0),
    Z_A(1);

    companion object {
        fun fromInt(value: Int): TableListSortOrder {
            return entries.firstOrNull { it.value == value } ?: A_Z
        }
    }
}

enum class CodeLanguage(val extension: String, val monacoType: String) {
    INI("ini", monacoType = "ini"),
    LOG("log", monacoType = "plaintext"),
    VBSCRIPT("vbs", monacoType = "vb"),
    TXT("txt", monacoType = "plaintext");

    companion object {
        fun fromExtension(extension: String): CodeLanguage {
            return entries.firstOrNull { it.extension.equals(extension, ignoreCase = true) } ?: TXT
        }

        fun fromFile(file: File): CodeLanguage {
            val fileExtension = file.extension.takeIf { it.isNotEmpty() }?.lowercase()
            return fileExtension?.let { fromExtension(it) } ?: TXT
        }
    }
}
