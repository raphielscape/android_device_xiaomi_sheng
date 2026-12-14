// SPDX-License-Identifier: Apache-2.0
package org.lineageos.sheng.pen;

import android.content.Context;
import android.icu.util.ULocale;
import java.util.Locale;

/** The shared pen controls carry built-in Simplified Chinese and English names. */
final class PenLocale {
    private PenLocale() {}

    // Match the values-zh-rCN resources: zh-TW and zh-HK resolve to English resources, so use
    // English names there as well.
    static boolean simplifiedChinese(Context context) {
        Locale locale = context.getResources().getConfiguration().getLocales().get(0);
        return locale.getLanguage().equals("zh")
                && "Hans".equals(ULocale.addLikelySubtags(ULocale.forLocale(locale)).getScript());
    }
}
