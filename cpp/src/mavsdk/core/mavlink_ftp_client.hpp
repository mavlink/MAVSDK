#pragma once

#include <chrono>
#include <cinttypes>
#include <functional>
#include <fstream>
#include <deque>
#include <unordered_map>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "mavlink_include.hpp"
#include "timeout_handler.hpp"
#include <asio/io_context.hpp>
#include <asio/post.hpp>

// As found in
// https://stackoverflow.com/questions/1537964#answer-3312896
#ifdef _MSC_VER // MSVC
#define PACK(__Declaration__) __pragma(pack(push, 1)) __Declaration__ __pragma(pack(pop))
#else
#define PACK(__Declaration__) __Declaration__ __attribute__((__packed__))
#endif

namespace mavsdk {

class SystemImpl;

class MavlinkFtpClient {
public:
    explicit MavlinkFtpClient(SystemImpl& system_impl);
    ~MavlinkFtpClient();

    /**
     * @brief Possible results returned for FTP commands
     */
    enum class ClientResult {
        Unknown, /**< @brief Unknown result. */
        Success, /**< @brief Success. */
        Next, /**< @brief Intermediate message showing progress. */
        Timeout, /**< @brief Timeout. */
        Busy, /**< @brief Operation is already in progress. */
        FileIoError, /**< @brief File IO operation error. */
        FileExists, /**< @brief File exists already. */
        FileDoesNotExist, /**< @brief File does not exist. */
        FileProtected, /**< @brief File is write protected. */
        InvalidParameter, /**< @brief Invalid parameter. */
        Unsupported, /**< @brief Unsupported command. */
        ProtocolError, /**< @brief General protocol error. */
        NoSystem, /**< @brief No system connected. */
        DirectoryNotEmpty, /**< @brief Directory is not empty. */
        Cancelled, /**< @brief Transfer was cancelled. */
    };

    friend std::ostream& operator<<(std::ostream& str, ClientResult const& result);

    struct ProgressData {
        uint32_t bytes_transferred{}; /**< @brief The number of bytes already transferred. */
        uint32_t total_bytes{}; /**< @brief The total bytes to transfer. */
    };

    /// @brief A single entry of a directory listing.
    struct ListDirEntry {
        enum class Type {
            Unknown, ///< Unknown entry type.
            File, ///< Regular file.
            Dir, ///< Directory.
        };
        std::string name{}; ///< Name of the file or directory.
        Type type{Type::Unknown}; ///< Whether the entry is a file or a directory.
        uint64_t size_bytes{0}; ///< Size of the file in bytes (0 for directories).
        uint64_t modification_time_s{
            0}; ///< Modification time in seconds since UNIX epoch (UTC), 0 if unknown.
    };

    using ResultCallback = std::function<void(ClientResult)>;
    using UploadCallback = std::function<void(ClientResult, ProgressData)>;
    using DownloadCallback = std::function<void(ClientResult, ProgressData)>;
    using ListDirectoryCallback = std::function<void(ClientResult, std::vector<ListDirEntry>)>;
    using AreFilesIdenticalCallback = std::function<void(ClientResult, bool)>;

    void do_work();

    void reset_async(ResultCallback callback);
    void download_async(
        const std::string& remote_file_path,
        const std::string& local_folder,
        bool use_burst,
        DownloadCallback callback,
        std::optional<uint8_t> maybe_target_compid = {},
        const void* owner = nullptr);
    void upload_async(
        const std::string& local_file_path,
        const std::string& remote_folder,
        UploadCallback callback,
        const void* owner = nullptr);
    void list_directory_async(const std::string& path, ListDirectoryCallback callback);
    void create_directory_async(const std::string& path, ResultCallback callback);
    void remove_directory_async(const std::string& path, ResultCallback callback);
    void remove_file_async(const std::string& path, ResultCallback callback);
    void
    rename_async(const std::string& from_path, const std::string& to_path, ResultCallback callback);
    void are_files_identical_async(
        const std::string& local_path,
        const std::string& remote_path,
        AreFilesIdenticalCallback callback);

    ClientResult set_root_directory(const std::string& root_dir);
    uint8_t get_our_compid();
    ClientResult set_target_compid(uint8_t component_id);

    void cancel_all_operations();

    /// @brief Cancel the uploads started with this owner, running and queued. Each callback gets
    /// Cancelled once: a queued upload's right away, the running one's once the server has closed
    /// the file or stopped answering. Other users of the client, such as the camera and component
    /// metadata downloads, share the queue but keep their transfers.
    void cancel_upload(const void* owner);

    /// @brief Cancel the downloads started with this owner, like cancel_upload(), and delete the
    /// partially downloaded file.
    void cancel_download(const void* owner);

private:
    /// @brief Give up when nothing has been received for this many times the
    /// configured timeout, however many retries that takes: a fade on a radio
    /// link can swallow several seconds without the transfer being lost. With
    /// the default timeout of 0.5s this is 30 seconds of silence.
    static constexpr double NO_PROGRESS_TIMEOUTS = 60.0;

    /// @brief Upper bound for the backoff between retries, in configured timeouts.
    static constexpr double MAX_RETRY_TIMEOUTS = 8.0;

    /// @brief How often a cancelled transfer asks the server to close the file before giving up.
    /// The caller is waiting, and a server closes an idle session by itself after a while.
    static constexpr unsigned CANCEL_TRIES = 3;

    /// @brief How many holes we keep track of in a burst download.
    /// Holes only accumulate within one burst part, and a part is around 35 KB with
    /// either server, so this is generous. If a part still manages to exceed it, we end
    /// the part early and ask for a new burst from the lowest offset we are missing,
    /// rather than letting the list grow with the file.
    static constexpr size_t MAX_MISSING_RANGES = 64;

    /// @brief Most holes tracked in a burst download before it is given up.
    /// MAX_MISSING_RANGES only makes us ask for a new burst and does not bound the list.
    /// A server can ignore that request and keep sending packets that each leave a hole.
    /// An honest server adds at most about one part (around 150 packets) of holes on top
    /// of MAX_MISSING_RANGES while the new burst is on its way.
    static constexpr size_t MAX_TRACKED_MISSING_RANGES = 16 * MAX_MISSING_RANGES;

    /// @brief Maximum data size in RequestHeader::data
    static constexpr uint8_t max_data_length = 239;

    /// @brief This is the payload which is in mavlink_file_transfer_protocol_t.payload.
    /// This needs to be packed, because it's typecasted from
    /// mavlink_file_transfer_protocol_t.payload, which starts at a 3 byte offset, causing an
    /// unaligned access to seq_number and offset
    PACK(struct PayloadHeader {
        uint16_t seq_number; ///< sequence number for message
        uint8_t session; ///< Session id for read and write commands
        uint8_t opcode; ///< Command opcode
        uint8_t size; ///< Size of data
        uint8_t req_opcode; ///< Request opcode returned in RSP_ACK, RSP_NAK message
        uint8_t burst_complete; ///< Only used if req_opcode=CMD_BURST_READ_FILE - 1: set of burst
        ///< packets complete, 0: More burst packets coming.
        uint8_t padding; ///< 32 bit alignment padding
        uint32_t offset; ///< Offsets for List and Read commands
        uint8_t data[max_data_length]; ///< command data, varies by Opcode
    });

    /// @brief Command opcodes
    enum Opcode : uint8_t {
        CMD_NONE, ///< ignored, always acked
        CMD_TERMINATE_SESSION, ///< Terminates open Read session
        CMD_RESET_SESSIONS, ///< Terminates all open Read sessions
        CMD_LIST_DIRECTORY, ///< List files in <path> from <offset>
        CMD_OPEN_FILE_RO, ///< Opens file at <path> for reading, returns <session>
        CMD_READ_FILE, ///< Reads <size> bytes from <offset> in <session>
        CMD_CREATE_FILE, ///< Creates file at <path> for writing, returns <session>
        CMD_WRITE_FILE, ///< Writes <size> bytes to <offset> in <session>
        CMD_REMOVE_FILE, ///< Remove file at <path>
        CMD_CREATE_DIRECTORY, ///< Creates directory at <path>
        CMD_REMOVE_DIRECTORY, ///< Removes Directory at <path>, must be empty
        CMD_OPEN_FILE_WO, ///< Opens file at <path> for writing, returns <session>
        CMD_TRUNCATE_FILE, ///< Truncate file at <path> to <offset> length
        CMD_RENAME, ///< Rename <path1> to <path2>
        CMD_CALC_FILE_CRC32, ///< Calculate CRC32 for file at <path>
        CMD_BURST_READ_FILE, ///< Burst download session file
        CMD_LIST_DIRECTORY_WITH_TIME =
            16, ///< List files in <path> from <offset>, with modification time

        RSP_ACK = 128, ///< Ack response
        RSP_NAK ///< Nak response
    };

    struct DownloadItem {
        std::string remote_path{};
        std::string local_folder{};
        DownloadCallback callback{};
        std::ofstream ofstream{};
        std::size_t file_size{0};
        std::size_t bytes_transferred{0};
        int last_progress_percentage{-1};
    };

    struct DownloadBurstItem {
        std::string remote_path{};
        std::string local_folder{};
        DownloadCallback callback{};
        std::ofstream ofstream{};
        uint32_t file_size{0};
        struct MissingData {
            size_t offset;
            size_t size;
        };
        std::deque<MissingData> missing_data{};
        size_t current_offset{0};
    };

    struct UploadItem {
        std::string local_file_path{};
        std::string remote_folder{};
        UploadCallback callback{};
        std::ifstream ifstream{};
        std::size_t file_size{0};
        std::size_t bytes_transferred{0};
        int last_progress_percentage{-1};
    };

    struct RemoveItem {
        std::string path{};
        ResultCallback callback{};
    };

    struct RenameItem {
        std::string from_path{};
        std::string to_path{};
        ResultCallback callback{};
    };

    struct CreateDirItem {
        std::string path{};
        ResultCallback callback{};
    };

    struct RemoveDirItem {
        std::string path{};
        ResultCallback callback{};
    };

    struct CompareFilesItem {
        std::string local_path{};
        std::string remote_path{};
        uint32_t local_crc{};
        AreFilesIdenticalCallback callback{};
    };

    struct ListDirItem {
        std::string path{};
        ListDirectoryCallback callback{};
        uint32_t offset{0};
        std::vector<ListDirEntry> entries{};
        // Try CMD_LIST_DIRECTORY_WITH_TIME first and fall back to CMD_LIST_DIRECTORY if the
        // server does not support it.
        bool with_time{true};
    };

    using Item = std::variant<
        DownloadItem,
        DownloadBurstItem,
        UploadItem,
        RemoveItem,
        RenameItem,
        CreateDirItem,
        RemoveDirItem,
        CompareFilesItem,
        ListDirItem>;

    struct Work {
        Item item;
        PayloadHeader payload{}; // The last payload saved for retries
        unsigned consecutive_timeouts{0};
        std::chrono::steady_clock::time_point last_progress{std::chrono::steady_clock::now()};
        bool started{false};
        bool cancelling{false}; // Waiting for the server to close the file of a cancelled transfer
        const void* owner{nullptr}; // Who may cancel it
        Opcode last_opcode{};
        uint16_t last_received_seq_number{0}; // used for burst duplicate detection
        uint8_t target_compid{};
        Work(Item new_item, uint8_t target_compid_) :
            item(std::move(new_item)),
            target_compid(target_compid_)
        {}

        /// @brief Called whenever the other side answered, so the transfer is alive.
        void note_progress()
        {
            consecutive_timeouts = 0;
            last_progress = std::chrono::steady_clock::now();
        }

        /// @brief True once nothing has been received for budget_s.
        bool gave_up(double budget_s) const
        {
            return std::chrono::steady_clock::now() - last_progress >
                   std::chrono::duration<double>(budget_s);
        }
    };

    /// @brief Possible server results returned for requests.
    enum ServerResult : uint8_t {
        SUCCESS,
        ERR_FAIL, ///< Unknown failure
        ERR_FAIL_ERRNO, ///< Command failed, errno sent back in PayloadHeader.data[1]
        ERR_INVALID_DATA_SIZE, ///< PayloadHeader.size is invalid
        ERR_INVALID_SESSION, ///< Session is not currently open
        ERR_NO_SESSIONS_AVAILABLE, ///< All available Sessions in use
        ERR_EOF, ///< Offset past end of file for List and Read commands
        ERR_UNKOWN_COMMAND, ///< Unknown command opcode
        ERR_FAIL_FILE_EXISTS, ///< File exists already
        ERR_FAIL_FILE_PROTECTED, ///< File is write protected
        ERR_FAIL_FILE_DOES_NOT_EXIST, ///< File does not exist

        // These error codes are returned to client without contacting the server
        ERR_TIMEOUT = 200, ///< Timeout
        ERR_FILE_IO_ERROR, ///< File IO operation error
    };

    static constexpr auto DIRENT_FILE = "F"; ///< Identifies File returned from List command
    static constexpr auto DIRENT_DIR = "D"; ///< Identifies Directory returned from List command
    static constexpr auto DIRENT_SKIP = "S"; ///< Identifies Skipped entry from List command

    static_assert(
        sizeof(PayloadHeader) == sizeof(mavlink_file_transfer_protocol_t::payload),
        "PayloadHeader size is incorrect.");

    struct SessionInfo {
        int fd{-1};
        uint32_t file_size{0};
        bool stream_download{false};
        uint32_t stream_offset{0};
        uint16_t stream_seq_number{0};
        uint32_t stream_target_system_id{0};
        unsigned stream_chunk_transmitted{0};
    };

    bool download_start(Work& work, DownloadItem& item);
    bool download_continue(Work& work, DownloadItem& item, PayloadHeader* payload);
    void request_read(Work& work, size_t offset, size_t size);
    /// @brief True if the server refused a read that asked for less than fits in a packet.
    static bool is_refused_short_read(const Work& work, ServerResult result);

    bool download_burst_start(Work& work, DownloadBurstItem& item);
    bool download_burst_continue(Work& work, DownloadBurstItem& item, PayloadHeader* payload);
    void download_burst_end(Work& work);
    /// @brief Write data that arrived for a burst download at its own offset, wherever in
    /// the file that is, and keep the list of holes up to date.
    bool burst_absorb(DownloadBurstItem& item, size_t offset, const uint8_t* data, size_t size);
    /// @brief Take a range out of the list of holes, splitting a hole if it was filled in
    /// the middle.
    static void burst_mark_received(DownloadBurstItem& item, size_t offset, size_t size);
    /// @brief The lowest offset we still need, which is where a new burst should start.
    static size_t burst_next_needed_offset(const DownloadBurstItem& item);
    /// @brief Ask for whatever is needed next: the holes of the part that just ended, or
    /// the next part.
    void request_burst_next(Work& work, DownloadBurstItem& item);
    void request_burst(Work& work, DownloadBurstItem& item, size_t offset);
    void request_next_rest(Work& work, DownloadBurstItem& item);
    size_t burst_bytes_transferred(DownloadBurstItem& item);

    bool upload_start(Work& work, UploadItem& item);
    bool upload_continue(Work& work, UploadItem& item);

    bool remove_start(Work& work, RemoveItem& item);

    bool rename_start(Work& work, RenameItem& item);

    bool create_dir_start(Work& work, CreateDirItem& item);

    bool remove_dir_start(Work& work, RemoveDirItem& item);

    bool compare_files_start(Work& work, CompareFilesItem& item);

    bool list_dir_start(Work& work, ListDirItem& item);
    bool list_dir_continue(Work& work, ListDirItem& item, PayloadHeader* payload);
    void list_dir_finish(ListDirItem& item);

    void terminate_session(Work& work);

    void cancel_transfers(const std::function<bool(const Work&)>& matches);
    void cancel_start(Work& work);
    static void cancel_finish(Work& work);

    static ClientResult result_from_nak(PayloadHeader* payload);

    void timeout();
    void start_timer(std::optional<double> duration_s = {});
    /// @brief Timeout to use for the next attempt, backing off while retries fail.
    double retry_timeout_s(const Work& work) const;
    /// @brief How long a transfer may go without an answer before we give up.
    double no_progress_timeout_s() const;
    /// @brief Called for answers that we discard, which still show the link works.
    void note_link_alive();

    /// @brief Set while retrying, so that nested calls to start_timer() back off too.
    std::optional<double> _retry_timeout_s{};
    void stop_timer();

    ClientResult calc_local_file_crc32(const std::string& path, uint32_t& csum);

    static ClientResult translate(ServerResult result);
    void send_mavlink_ftp_message(const PayloadHeader& payload, uint8_t target_compid);

    uint8_t get_target_component_id();

    void process_mavlink_ftp_message(const mavlink_message_t& msg);
    void enqueue_work(std::shared_ptr<Work> work);

    SystemImpl& _system_impl;
    asio::io_context& _io_context;

    uint8_t _target_component_id = 0;
    bool _target_component_id_set{false};
    uint8_t _session = 0;
    uint8_t _network_id = 0;

    TimeoutHandler::Cookie _timeout_cookie{};

    std::deque<std::shared_ptr<Work>> _work_queue{};

    uint16_t _last_sent_seq_number{0};

    bool _debugging{false};
};

} // namespace mavsdk
