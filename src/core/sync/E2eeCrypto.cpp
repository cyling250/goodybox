#include "E2eeCrypto.h"

#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonObject>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <bcrypt.h>
#include <wincrypt.h>
#endif

namespace goodybox {
namespace e2ee {

namespace {
QByteArray accountSalt(const QString &username)
{
    const QByteArray input =
        QByteArrayLiteral("goodybox-e2ee-v1:") + username.trimmed().toLower().toUtf8();
    return QCryptographicHash::hash(input, QCryptographicHash::Sha256);
}
} // namespace

QByteArray deriveMasterKey(const QString &username, const QString &passphrase)
{
    if (passphrase.isEmpty())
        return {};
#ifdef _WIN32
    BCRYPT_ALG_HANDLE hAlg = nullptr;
    if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(
            &hAlg, BCRYPT_SHA256_ALGORITHM, nullptr, BCRYPT_ALG_HANDLE_HMAC_FLAG))) {
        return {};
    }
    const QByteArray pw = passphrase.toUtf8();
    const QByteArray salt = accountSalt(username);
    QByteArray out(kKeyBytes, '\0');
    const NTSTATUS st = BCryptDeriveKeyPBKDF2(
        hAlg,
        reinterpret_cast<PUCHAR>(const_cast<char *>(pw.constData())),
        static_cast<ULONG>(pw.size()),
        reinterpret_cast<PUCHAR>(const_cast<char *>(salt.constData())),
        static_cast<ULONG>(salt.size()),
        static_cast<ULONGLONG>(kPbkdf2Iterations),
        reinterpret_cast<PUCHAR>(out.data()),
        static_cast<ULONG>(out.size()),
        0);
    BCryptCloseAlgorithmProvider(hAlg, 0);
    return BCRYPT_SUCCESS(st) ? out : QByteArray();
#else
    Q_UNUSED(username);
    return {};
#endif
}

QString encryptEnvelope(const QByteArray &key32, const QByteArray &plaintext,
                        const QByteArray &aad)
{
    if (key32.size() != kKeyBytes)
        return {};
#ifdef _WIN32
    BCRYPT_ALG_HANDLE hAlg = nullptr;
    BCRYPT_KEY_HANDLE hKey = nullptr;
    QString result;

    do {
        if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_AES_ALGORITHM, nullptr, 0)))
            break;
        if (!BCRYPT_SUCCESS(BCryptSetProperty(
                hAlg, BCRYPT_CHAINING_MODE,
                reinterpret_cast<PUCHAR>(const_cast<wchar_t *>(BCRYPT_CHAIN_MODE_GCM)),
                static_cast<ULONG>(sizeof(BCRYPT_CHAIN_MODE_GCM)), 0)))
            break;
        if (!BCRYPT_SUCCESS(BCryptGenerateSymmetricKey(
                hAlg, &hKey, nullptr, 0,
                reinterpret_cast<PUCHAR>(const_cast<char *>(key32.constData())),
                static_cast<ULONG>(key32.size()), 0)))
            break;

        QByteArray iv(kIvBytes, '\0');
        if (!BCRYPT_SUCCESS(BCryptGenRandom(
                nullptr, reinterpret_cast<PUCHAR>(iv.data()),
                static_cast<ULONG>(iv.size()), BCRYPT_USE_SYSTEM_PREFERRED_RNG)))
            break;

        QByteArray tag(kTagBytes, '\0');
        QByteArray cipher(plaintext.size(), '\0');
        BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO authInfo;
        BCRYPT_INIT_AUTH_MODE_INFO(authInfo);
        authInfo.pbNonce = reinterpret_cast<PUCHAR>(iv.data());
        authInfo.cbNonce = static_cast<ULONG>(iv.size());
        if (!aad.isEmpty()) {
            authInfo.pbAuthData = reinterpret_cast<PUCHAR>(const_cast<char *>(aad.constData()));
            authInfo.cbAuthData = static_cast<ULONG>(aad.size());
        }
        authInfo.pbTag = reinterpret_cast<PUCHAR>(tag.data());
        authInfo.cbTag = static_cast<ULONG>(tag.size());

        ULONG outLen = 0;
        const NTSTATUS st = BCryptEncrypt(
            hKey,
            plaintext.isEmpty() ? nullptr : reinterpret_cast<PUCHAR>(const_cast<char *>(plaintext.constData())),
            static_cast<ULONG>(plaintext.size()),
            &authInfo,
            nullptr, 0,
            cipher.isEmpty() ? nullptr : reinterpret_cast<PUCHAR>(cipher.data()),
            static_cast<ULONG>(cipher.size()),
            &outLen, 0);
        if (!BCRYPT_SUCCESS(st))
            break;
        cipher.resize(static_cast<qsizetype>(outLen));

        QByteArray combined;
        combined.reserve(kIvBytes + cipher.size() + kTagBytes);
        combined.append(iv);
        combined.append(cipher);
        combined.append(tag);
        result = QStringLiteral("gb1:") + QString::fromLatin1(combined.toBase64());
    } while (false);

    if (hKey) BCryptDestroyKey(hKey);
    if (hAlg) BCryptCloseAlgorithmProvider(hAlg, 0);
    return result;
#else
    Q_UNUSED(plaintext);
    Q_UNUSED(aad);
    return {};
#endif
}

std::optional<QByteArray> decryptEnvelope(const QByteArray &key32, const QString &envelope,
                                          const QByteArray &aad)
{
    if (key32.size() != kKeyBytes || !isEncryptedEnvelope(envelope))
        return std::nullopt;
    const QByteArray combined = QByteArray::fromBase64(envelope.mid(4).toLatin1());
    if (combined.size() < kIvBytes + kTagBytes)
        return std::nullopt;

#ifdef _WIN32
    const QByteArray iv = combined.left(kIvBytes);
    const QByteArray tag = combined.right(kTagBytes);
    const QByteArray cipher = combined.mid(kIvBytes, combined.size() - kIvBytes - kTagBytes);

    BCRYPT_ALG_HANDLE hAlg = nullptr;
    BCRYPT_KEY_HANDLE hKey = nullptr;
    std::optional<QByteArray> out;

    do {
        if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_AES_ALGORITHM, nullptr, 0)))
            break;
        if (!BCRYPT_SUCCESS(BCryptSetProperty(
                hAlg, BCRYPT_CHAINING_MODE,
                reinterpret_cast<PUCHAR>(const_cast<wchar_t *>(BCRYPT_CHAIN_MODE_GCM)),
                static_cast<ULONG>(sizeof(BCRYPT_CHAIN_MODE_GCM)), 0)))
            break;
        if (!BCRYPT_SUCCESS(BCryptGenerateSymmetricKey(
                hAlg, &hKey, nullptr, 0,
                reinterpret_cast<PUCHAR>(const_cast<char *>(key32.constData())),
                static_cast<ULONG>(key32.size()), 0)))
            break;

        QByteArray plain(cipher.size(), '\0');
        BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO authInfo;
        BCRYPT_INIT_AUTH_MODE_INFO(authInfo);
        authInfo.pbNonce = reinterpret_cast<PUCHAR>(const_cast<char *>(iv.constData()));
        authInfo.cbNonce = static_cast<ULONG>(iv.size());
        if (!aad.isEmpty()) {
            authInfo.pbAuthData = reinterpret_cast<PUCHAR>(const_cast<char *>(aad.constData()));
            authInfo.cbAuthData = static_cast<ULONG>(aad.size());
        }
        authInfo.pbTag = reinterpret_cast<PUCHAR>(const_cast<char *>(tag.constData()));
        authInfo.cbTag = static_cast<ULONG>(tag.size());

        ULONG outLen = 0;
        const NTSTATUS st = BCryptDecrypt(
            hKey,
            cipher.isEmpty() ? nullptr : reinterpret_cast<PUCHAR>(const_cast<char *>(cipher.constData())),
            static_cast<ULONG>(cipher.size()),
            &authInfo,
            nullptr, 0,
            plain.isEmpty() ? nullptr : reinterpret_cast<PUCHAR>(plain.data()),
            static_cast<ULONG>(plain.size()),
            &outLen, 0);
        if (!BCRYPT_SUCCESS(st))
            break;
        plain.resize(static_cast<qsizetype>(outLen));
        out = plain;
    } while (false);

    if (hKey) BCryptDestroyKey(hKey);
    if (hAlg) BCryptCloseAlgorithmProvider(hAlg, 0);
    return out;
#else
    Q_UNUSED(aad);
    return std::nullopt;
#endif
}

QString protectKeyDpapi(const QByteArray &key32)
{
    if (key32.size() != kKeyBytes)
        return {};
#ifdef _WIN32
    DATA_BLOB inBlob{ static_cast<DWORD>(key32.size()),
                      reinterpret_cast<BYTE *>(const_cast<char *>(key32.constData())) };
    DATA_BLOB outBlob{};
    if (!CryptProtectData(&inBlob, L"GoodyBoxSyncE2EE", nullptr, nullptr, nullptr,
                          CRYPTPROTECT_UI_FORBIDDEN, &outBlob)) {
        return {};
    }
    const QByteArray protectedBytes(reinterpret_cast<const char *>(outBlob.pbData),
                                    static_cast<qsizetype>(outBlob.cbData));
    LocalFree(outBlob.pbData);
    return QString::fromLatin1(protectedBytes.toBase64());
#else
    return {};
#endif
}

QByteArray unprotectKeyDpapi(const QString &dpapiBase64)
{
    if (dpapiBase64.trimmed().isEmpty())
        return {};
#ifdef _WIN32
    const QByteArray blob = QByteArray::fromBase64(dpapiBase64.trimmed().toLatin1());
    if (blob.isEmpty())
        return {};
    DATA_BLOB inBlob{ static_cast<DWORD>(blob.size()),
                      reinterpret_cast<BYTE *>(const_cast<char *>(blob.constData())) };
    DATA_BLOB outBlob{};
    if (!CryptUnprotectData(&inBlob, nullptr, nullptr, nullptr, nullptr,
                            CRYPTPROTECT_UI_FORBIDDEN, &outBlob)) {
        return {};
    }
    const QByteArray plain(reinterpret_cast<const char *>(outBlob.pbData),
                           static_cast<qsizetype>(outBlob.cbData));
    SecureZeroMemory(outBlob.pbData, outBlob.cbData);
    LocalFree(outBlob.pbData);
    return plain.size() == kKeyBytes ? plain : QByteArray();
#else
    return {};
#endif
}

SyncItem encryptSyncItem(const SyncItem &plain, const QByteArray &key32)
{
    if (key32.size() != kKeyBytes || plain.deleted)
        return plain;
    QJsonObject secret;
    secret.insert(QStringLiteral("title"), plain.title);
    secret.insert(QStringLiteral("desc"), plain.desc);
    secret.insert(QStringLiteral("text"), plain.text);
    secret.insert(QStringLiteral("done"), plain.done);
    secret.insert(QStringLiteral("time"), plain.time);
    secret.insert(QStringLiteral("remindMinutes"), plain.remindMinutes);

    const QByteArray aad = QByteArrayLiteral("todo:") + plain.uuid.toUtf8();
    const QString env = encryptEnvelope(
        key32, QJsonDocument(secret).toJson(QJsonDocument::Compact), aad);
    if (env.isEmpty())
        return plain;

    SyncItem out = plain;
    out.title.clear();
    out.desc.clear();
    out.text.clear();
    out.done = false;
    out.time.clear();
    out.remindMinutes = -1;
    out.cipher = env;
    return out;
}

SyncItem decryptSyncItem(const SyncItem &wire, const QByteArray &key32, bool *ok)
{
    if (!isEncryptedEnvelope(wire.cipher)) {
        if (ok) *ok = true;
        return wire; // 兼容历史明文条目
    }
    const QByteArray aad = QByteArrayLiteral("todo:") + wire.uuid.toUtf8();
    const auto plainOpt = decryptEnvelope(key32, wire.cipher, aad);
    if (!plainOpt.has_value()) {
        if (ok) *ok = false;
        SyncItem locked = wire;
        locked.title = QStringLiteral("🔒 已加密（请设置同步加密口令）");
        locked.text = locked.title;
        locked.desc.clear();
        return locked;
    }
    const QJsonObject obj = QJsonDocument::fromJson(*plainOpt).object();
    SyncItem out = wire;
    out.title = obj.value(QStringLiteral("title")).toString();
    out.desc = obj.value(QStringLiteral("desc")).toString();
    out.text = obj.value(QStringLiteral("text")).toString();
    out.done = obj.value(QStringLiteral("done")).toBool(false);
    out.time = obj.value(QStringLiteral("time")).toString();
    out.remindMinutes = obj.value(QStringLiteral("remindMinutes")).toInt(-1);
    out.cipher.clear();
    if (ok) *ok = true;
    return out;
}

} // namespace e2ee
} // namespace goodybox
