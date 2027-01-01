# SPDX-FileCopyrightText: 2026 Baris Altuncay
# SPDX-License-Identifier: GPL-3.0-or-later

# Called from C++ by name. The methods with native code are kept by the default rules.
-keepclassmembers class io.github.issue.qsatip.Core {
    void onChanged(int);
    void onStream();
}
-keepclassmembers class io.github.issue.qsatip.TvPlayer {
    void on*(...);
}
-keepclassmembers class io.github.issue.qsatip.Export {
    boolean goOn(double);
}
# Qt's C++ side looks up its Java classes by name.
-keep class org.qtproject.qt.android.** { *; }
-dontwarn org.qtproject.qt.android.**

# For crash reports; mapping.txt turns the short names back.
-keepattributes SourceFile,LineNumberTable
