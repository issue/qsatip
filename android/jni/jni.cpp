// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later

// The JNI side of the Android app. Qt and the core run on a thread of their
// own, as the app's main thread belongs to Android; calls from Kotlin wait
// for that thread.

#include "QSatipBridge.h"

#include <QCoreApplication>
#include <QMetaObject>

#include <jni.h>

#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

namespace {

JavaVM *javaVm = nullptr;
jclass coreClass = nullptr;
jmethodID onChangedMethod = nullptr;

// Runs f on Qt's thread and returns its result.
template<typename F>
auto onQt(F f)
{
    using R = decltype(f());
    if constexpr (std::is_void_v<R>) {
        QMetaObject::invokeMethod(qApp, f, Qt::BlockingQueuedConnection);
    } else {
        R result{};
        QMetaObject::invokeMethod(qApp, [&] { result = f(); }, Qt::BlockingQueuedConnection);
        return result;
    }
}

// On Qt's thread, which stays attached to the VM.
void changed(void *, int what)
{
    JNIEnv *env = nullptr;
    if (javaVm->GetEnv(reinterpret_cast<void **>(&env), JNI_VERSION_1_6) != JNI_OK)
        javaVm->AttachCurrentThread(&env, nullptr);
    env->CallStaticVoidMethod(coreClass, onChangedMethod, jint(what));
}

jstring toJava(JNIEnv *env, const std::string &s)
{
    return env->NewStringUTF(s.c_str());
}

std::string fromJava(JNIEnv *env, jstring s)
{
    const char *chars = env->GetStringUTFChars(s, nullptr);
    std::string result(chars);
    env->ReleaseStringUTFChars(s, chars);
    return result;
}

jobjectArray toJava(JNIEnv *env, const std::vector<std::string> &list)
{
    jobjectArray array = env->NewObjectArray(jsize(list.size()), env->FindClass("java/lang/String"), nullptr);
    for (size_t i = 0; i < list.size(); ++i) {
        jstring s = toJava(env, list[i]);
        env->SetObjectArrayElement(array, jsize(i), s);
        env->DeleteLocalRef(s);
    }
    return array;
}

}

extern "C" {

JNIEXPORT void JNICALL Java_io_github_issue_qsatip_Core_nativeStart(JNIEnv *env, jclass cls, jstring pluginDir)
{
    if (coreClass)
        return;
    env->GetJavaVM(&javaVm);
    coreClass = static_cast<jclass>(env->NewGlobalRef(cls));
    onChangedMethod = env->GetStaticMethodID(cls, "onChanged", "(I)V");
    qputenv("QT_PLUGIN_PATH", QByteArray::fromStdString(fromJava(env, pluginDir)));

    std::mutex mutex;
    std::condition_variable started;
    bool ready = false;
    std::thread([&] {
        qsatip::start(changed, nullptr);
        {
            std::lock_guard lock(mutex);
            ready = true;
        }
        started.notify_one();
        QCoreApplication::exec();
    }).detach();
    std::unique_lock lock(mutex);
    started.wait(lock, [&] { return ready; });
}

JNIEXPORT jobjectArray JNICALL Java_io_github_issue_qsatip_Core_nativeServers(JNIEnv *env, jclass)
{
    const auto servers = onQt([] { return qsatip::servers(); });
    std::vector<std::string> list;
    for (const qsatip::Server &s : servers)
        list.push_back(s.name + '\n' + s.host + '\n' + s.tuners);
    return toJava(env, list);
}

JNIEXPORT void JNICALL Java_io_github_issue_qsatip_Core_nativeSelectServer(JNIEnv *, jclass, jint row)
{
    onQt([row] { qsatip::selectServer(row); });
}

JNIEXPORT void JNICALL Java_io_github_issue_qsatip_Core_nativeAddServer(JNIEnv *env, jclass, jstring address)
{
    const std::string a = fromJava(env, address);
    onQt([a] { qsatip::addServer(a); });
}

JNIEXPORT jobjectArray JNICALL Java_io_github_issue_qsatip_Core_nativeChannels(JNIEnv *env, jclass)
{
    const auto channels = onQt([] { return qsatip::channels(); });
    std::vector<std::string> list;
    for (const qsatip::Channel &c : channels)
        list.push_back(std::to_string(c.number) + '\n' + c.name);
    return toJava(env, list);
}

JNIEXPORT jstring JNICALL Java_io_github_issue_qsatip_Core_nativeStatus(JNIEnv *env, jclass)
{
    const auto status = onQt([] { return qsatip::status(); });
    return toJava(env, status.message);
}

JNIEXPORT jstring JNICALL Java_io_github_issue_qsatip_Core_nativeLog(JNIEnv *env, jclass)
{
    return toJava(env, onQt([] { return qsatip::logText(); }));
}

}
