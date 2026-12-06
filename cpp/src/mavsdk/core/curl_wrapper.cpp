#include "log.hpp"
#include "curl_wrapper.hpp"
#include "unused.hpp"
#include <iostream>
#include <mutex>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

namespace mavsdk {

void CurlWrapper::global_init()
{
    // Never paired with curl_global_cleanup(): the application or another library may still be
    // using curl, and the TLS library cleans up after itself at exit.
    static std::once_flag once;
    std::call_once(once, []() {
        if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
            LogErr("curl_global_init failed");
        }
    });
}

static constexpr size_t max_text_download_size_bytes = 16 * 1024 * 1024;

// converts curl output to string
// taken from
// https://stackoverflow.com/questions/9786150/save-curl-content-result-into-a-string-in-c
static size_t write_callback(void* contents, size_t size, size_t nmemb, void* userp)
{
    const size_t chunk_size = size * nmemb;
    auto* buffer = reinterpret_cast<std::string*>(userp);
    if (chunk_size > max_text_download_size_bytes ||
        buffer->size() > max_text_download_size_bytes - chunk_size) {
        return 0;
    }
    buffer->append(reinterpret_cast<char*>(contents), chunk_size);
    return chunk_size;
}

bool CurlWrapper::download_text(const std::string& url, std::string& content)
{
    auto curl = std::shared_ptr<CURL>(curl_easy_init(), curl_easy_cleanup);
    std::string readBuffer;

    if (nullptr != curl) {
        CURLcode res;

        curl_easy_setopt(curl.get(), CURLOPT_CONNECTTIMEOUT, 5L);
        curl_easy_setopt(curl.get(), CURLOPT_URL, url.c_str());
        curl_easy_setopt(
            curl.get(),
            CURLOPT_MAXFILESIZE_LARGE,
            static_cast<curl_off_t>(max_text_download_size_bytes));
        curl_easy_setopt(curl.get(), CURLOPT_WRITEFUNCTION, write_callback);
        curl_easy_setopt(curl.get(), CURLOPT_WRITEDATA, &readBuffer);
        curl_easy_setopt(curl.get(), CURLOPT_SSL_VERIFYPEER, 1L);
        curl_easy_setopt(curl.get(), CURLOPT_FOLLOWLOCATION, 1L);
#if LIBCURL_VERSION_NUM >= 0x075500
        curl_easy_setopt(curl.get(), CURLOPT_PROTOCOLS_STR, "http,https");
        curl_easy_setopt(curl.get(), CURLOPT_REDIR_PROTOCOLS_STR, "http,https");
#else
        curl_easy_setopt(curl.get(), CURLOPT_PROTOCOLS, CURLPROTO_HTTP | CURLPROTO_HTTPS);
        curl_easy_setopt(curl.get(), CURLOPT_REDIR_PROTOCOLS, CURLPROTO_HTTP | CURLPROTO_HTTPS);
#endif
        res = curl_easy_perform(curl.get());

        if (res == CURLcode::CURLE_OK) {
            content = std::move(readBuffer);
            return true;
        } else {
            content.clear();
            LogErr("Error while downloading text, curl error code: {}", curl_easy_strerror(res));
            return false;
        }
    } else {
        LogErr("Error: cannot start uploading because of curl initialization error. ");
        return false;
    }
}

size_t get_file_size(const std::string& path)
{
    std::streampos begin, end;
    std::ifstream my_file(path.c_str(), std::ios::binary);
    begin = my_file.tellg();
    my_file.seekg(0, std::ios::end);
    end = my_file.tellg();
    my_file.close();
    return ((end - begin) > 0) ? (end - begin) : 0;
}

template<typename T> std::string to_string(T value)
{
    std::ostringstream os;
    os << value;
    return os.str();
}

static int download_progress_update(
    void* p, curl_off_t dltotal, curl_off_t dlnow, curl_off_t ultotal, curl_off_t ulnow)
{
    UNUSED(ultotal);
    UNUSED(ulnow);

    auto* myp = reinterpret_cast<struct UpProgress*>(p);

    if (myp->max_download_size_bytes > 0 && dlnow > myp->max_download_size_bytes) {
        return 1;
    }

    if (myp->progress_callback == nullptr) {
        return 0;
    }

    if (dltotal == 0 || dlnow == 0) {
        myp->progress_callback(0, HttpStatus::Idle, CURLcode::CURLE_OK);
    } else {
        int percentage = static_cast<int>(100 * dlnow / dltotal);

        if (percentage > myp->progress_in_percentage) {
            myp->progress_in_percentage = percentage;
            myp->progress_callback(percentage, HttpStatus::Downloading, CURLcode::CURLE_OK);
        }
    }

    return 0;
}

bool CurlWrapper::download_file_to_path(
    const std::string& url,
    const std::string& path,
    const ProgressCallback& progress_callback,
    curl_off_t max_download_size_bytes)
{
    auto curl = std::shared_ptr<CURL>(curl_easy_init(), curl_easy_cleanup);
    FILE* fp;

    if (nullptr != curl) {
        CURLcode res;
        struct UpProgress progress;
        progress.progress_callback = progress_callback;
        progress.max_download_size_bytes = max_download_size_bytes;

        fp = fopen(path.c_str(), "wb");
        if (fp == nullptr) {
            LogErr("Error: cannot open file for writing: {}", path);
            if (nullptr != progress_callback) {
                progress_callback(0, HttpStatus::Error, CURLcode::CURLE_WRITE_ERROR);
            }
            return false;
        }
        curl_easy_setopt(curl.get(), CURLOPT_CONNECTTIMEOUT, 5L);
        curl_easy_setopt(curl.get(), CURLOPT_XFERINFOFUNCTION, download_progress_update);
        curl_easy_setopt(curl.get(), CURLOPT_PROGRESSDATA, &progress);
        curl_easy_setopt(curl.get(), CURLOPT_URL, url.c_str());
        if (max_download_size_bytes > 0) {
            curl_easy_setopt(curl.get(), CURLOPT_MAXFILESIZE_LARGE, max_download_size_bytes);
        }
        curl_easy_setopt(curl.get(), CURLOPT_WRITEFUNCTION, NULL);
        curl_easy_setopt(curl.get(), CURLOPT_WRITEDATA, fp);
        curl_easy_setopt(curl.get(), CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(curl.get(), CURLOPT_SSL_VERIFYPEER, 1L);
        curl_easy_setopt(curl.get(), CURLOPT_FOLLOWLOCATION, 1L);
#if LIBCURL_VERSION_NUM >= 0x075500
        curl_easy_setopt(curl.get(), CURLOPT_PROTOCOLS_STR, "http,https");
        curl_easy_setopt(curl.get(), CURLOPT_REDIR_PROTOCOLS_STR, "http,https");
#else
        curl_easy_setopt(curl.get(), CURLOPT_PROTOCOLS, CURLPROTO_HTTP | CURLPROTO_HTTPS);
        curl_easy_setopt(curl.get(), CURLOPT_REDIR_PROTOCOLS, CURLPROTO_HTTP | CURLPROTO_HTTPS);
#endif
        res = curl_easy_perform(curl.get());
        fclose(fp);

        if (res == CURLcode::CURLE_OK) {
            if (nullptr != progress_callback) {
                progress_callback(100, HttpStatus::Finished, res);
            }
            return true;
        } else {
            if (nullptr != progress_callback) {
                progress_callback(0, HttpStatus::Error, res);
            }
            remove(path.c_str());
            LogErr("Error while downloading file, curl error code: {}", curl_easy_strerror(res));
            return false;
        }
    } else {
        LogErr("Error: cannot start downloading file because of curl initialization error. ");
        return false;
    }
}

} // namespace mavsdk
