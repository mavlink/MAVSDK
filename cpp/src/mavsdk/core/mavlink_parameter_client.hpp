#pragma once

#include "autopilot_callback.hpp"
#include "log.hpp"
#include "mavlink_include.hpp"
#include "timeout_s_callback.hpp"
#include "param_value.hpp"
#include "mavlink_parameter_subscription.hpp"
#include "mavlink_parameter_cache.hpp"
#include "mavlink_parameter_helper.hpp"
#include "file_cache.hpp"
#include "mavsdk_export.h"
#include "timeout_handler.hpp"
#include <asio/io_context.hpp>
#include <asio/post.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <string>
#include <functional>
#include <utility>
#include <vector>
#include <map>
#include <optional>
#include <variant>

namespace mavsdk {

class Sender;
class MavlinkMessageHandler;

class MAVSDK_TEST_EXPORT MavlinkParameterClient : public MavlinkParameterSubscription {
public:
    MavlinkParameterClient() = delete;
    explicit MavlinkParameterClient(
        Sender& parent,
        MavlinkMessageHandler& message_handler,
        TimeoutHandler& timeout_handler,
        TimeoutSCallback timeout_s_callback,
        AutopilotCallback autopilot_callback,
        uint32_t target_system_id,
        uint8_t target_component_id = MAV_COMP_ID_AUTOPILOT1,
        bool use_extended_protocol = false);
    ~MavlinkParameterClient();

    // Non-copyable
    MavlinkParameterClient(const MavlinkParameterClient&) = delete;
    const MavlinkParameterClient& operator=(const MavlinkParameterClient&) = delete;

    enum class Result {
        Success,
        Timeout,
        ConnectionError,
        WrongType,
        ParamNameTooLong,
        NotFound,
        ValueUnsupported,
        Failed,
        ParamValueTooLong,
        StringTypeUnsupported,
        InconsistentData,
        UnknownError,
        DoesNotExist,
        ValueOutOfRange,
        PermissionDenied,
        ComponentNotFound,
        ReadOnly,
        TypeUnsupported,
        TypeMismatch,
        ReadFail,
    };

    Result set_param(const std::string& name, const ParamValue& value);

    using SetParamCallback = std::function<void(Result result)>;

    // This call requires knowing the exact type of the parameter to set.
    void set_param_async(
        const std::string& name,
        const ParamValue& value,
        const SetParamCallback& callback,
        const void* cookie);

    Result set_param_int(const std::string& name, int32_t value);

    void set_param_int_async(
        const std::string& name,
        int32_t value,
        const SetParamCallback& callback,
        const void* cookie);

    Result set_param_float(const std::string& name, float value);

    void set_param_float_async(
        const std::string& name, float value, const SetParamCallback& callback, const void* cookie);

    Result set_param_custom(const std::string& name, const std::string& value);

    void set_param_custom_async(
        const std::string& name,
        const std::string& value,
        const SetParamCallback& callback,
        const void* cookie = nullptr);

    using GetParamAnyCallback = std::function<void(Result, ParamValue)>;

    void get_param_async(
        const std::string& name, const GetParamAnyCallback& callback, const void* cookie);
    std::pair<Result, ParamValue> get_param(const std::string& name);

    // The ParamValue is constructed just to infer the type.
    void get_param_async(
        const std::string& name,
        const ParamValue& value_type,
        const GetParamAnyCallback& callback,
        const void* cookie);

    // This could replace the code above.
    // We use get_param_async to get the current type and value for a parameter, then check the type
    // of the obtained parameter and return the result with the appropriate error codes via the
    // callback.
    template<class T> using GetParamTypesafeCallback = std::function<void(Result, T value)>;

    template<class T>
    void get_param_async_typesafe(
        const std::string& name, GetParamTypesafeCallback<T> callback, const void* cookie);

    std::pair<Result, float> get_param_float(const std::string& name);

    using GetParamFloatCallback = std::function<void(Result, float)>;

    void get_param_float_async(
        const std::string& name, const GetParamFloatCallback& callback, const void* cookie);

    std::pair<Result, int32_t> get_param_int(const std::string& name);

    using GetParamIntCallback = std::function<void(Result, int32_t)>;

    void get_param_int_async(
        const std::string& name, const GetParamIntCallback& callback, const void* cookie);

    std::pair<Result, std::string> get_param_custom(const std::string& name);

    using GetParamCustomCallback = std::function<void(Result, const std::string& value)>;

    void get_param_custom_async(
        const std::string& name, const GetParamCustomCallback& callback, const void* cookie);

    struct AllParams {
        std::map<std::string, ParamValue> values{};
        std::map<std::string, ParamValue> defaults{}; // Only params with a known default
    };

    using GetAllParamsCallback = std::function<void(Result result, AllParams all_params)>;

    void get_all_params_async(GetAllParamsCallback callback, void* cookie);
    std::pair<Result, AllParams> get_all_params();

    void cancel_all_param(const void* cookie);

    void clear_cache();

    enum class PackedParamsResult {
        Success,
        Unsupported, // Not served by this component, don't try again.
        Failed,
    };
    using PackedParamsCallback =
        std::function<void(PackedParamsResult result, std::vector<uint8_t> data)>;
    // Starts a download of @PARAM/param.pck, returns false if it can't be used right now.
    using PackedParamsDownloader = std::function<bool(PackedParamsCallback callback)>;

    // Both need to be set before the client is used.
    void set_packed_params_downloader(PackedParamsDownloader downloader);
    void set_disk_cache_directory(const std::filesystem::path& path);

    // Removes the params of this component from the disk cache and memory.
    void clear_disk_cache();

    void do_work();

    friend MAVSDK_TEST_EXPORT std::ostream& operator<<(std::ostream&, const Result&);

private:
    const double _get_all_timeout_factor = 4.0;

    // Give up getting all params after this many retries without a new one. A fade on a radio link
    // can swallow several seconds, so this is as patient as the FTP client. With the default
    // timeout of 0.5s this is 30 seconds of silence.
    static constexpr unsigned _get_all_missing_retries = 60;

    struct WorkItemSet {
        const std::string param_name;
        const ParamValue param_value;
        const SetParamCallback callback;
    };

    struct WorkItemGet {
        // We can get a parameter from the server by either its string id or index.
        const std::variant<std::string, int16_t> param_identifier;
        const GetParamAnyCallback callback;
    };

    enum class GetAllStage {
        HashCheck, // PX4: ask for _HASH_CHECK to look up the disk cache.
        PackedDownload, // FTP download of @PARAM/param.pck.
        List, // PARAM_REQUEST_LIST.
        HashVerify, // PX4: check _HASH_CHECK didn't change before storing to disk.
    };

    struct WorkItemGetAll {
        const GetAllParamsCallback callback;
        uint16_t count;
        bool rerequesting;
        GetAllStage stage{GetAllStage::List};
        std::optional<uint32_t> hash{};
        unsigned hash_retries{1};
        unsigned restarts_left{3};
        unsigned missing_retries_left{_get_all_missing_retries};
    };

    struct WorkItem {
        using WorkItemVariant = std::variant<WorkItemGet, WorkItemSet, WorkItemGetAll>;
        WorkItemVariant work_item_variant;
        const void* cookie{nullptr};
        unsigned retries_to_do = 5;
        bool already_requested{false};

        WorkItem() = delete;
        WorkItem(WorkItemVariant new_work_item_variant, const void* new_cookie) :
            work_item_variant(std::move(new_work_item_variant)),
            cookie(new_cookie) {};
    };
    void process_param_value(const mavlink_message_t& message);
    void process_param_ext_value(const mavlink_message_t& message);
    void process_param_ext_ack(const mavlink_message_t& message);
    void process_param_error(const mavlink_message_t& message);
    void receive_timeout();

    bool send_set_param_message(WorkItemSet& work_item);
    bool send_get_param_message(WorkItemGet& work_item);
    bool send_get_param_message(
        const std::array<char, PARAM_ID_LEN>& param_id_buff, int16_t param_index);
    bool send_request_list_message();

    bool request_next_missing(uint16_t count);
    bool param_set_changed(
        const WorkItemGetAll& item, const std::string& param_id, uint16_t index, uint16_t count)
        const;
    void restart_get_all(WorkItemGetAll& item);

    void start_get_all(const std::shared_ptr<WorkItem>& work, WorkItemGetAll& item);
    void start_get_all_download(const std::shared_ptr<WorkItem>& work, WorkItemGetAll& item);
    void start_get_all_list(WorkItemGetAll& item);
    bool start_get_all_hash_request(WorkItemGetAll& item, GetAllStage stage);
    void process_hash_check(const ParamValue& value);
    void process_packed_params(
        const std::shared_ptr<WorkItem>& work, PackedParamsResult result, std::vector<uint8_t> data);
    void get_all_complete(WorkItemGetAll& item);
    void finish_get_all(WorkItemGetAll& item, Result result);

    [[nodiscard]] bool use_hash_check() const;
    [[nodiscard]] std::string disk_cache_tag(uint32_t hash) const;
    [[nodiscard]] std::string disk_cache_prefix() const;
    bool load_from_disk_cache(uint32_t hash);
    void store_to_disk_cache(uint32_t hash);
    bool add_packed_params(const std::vector<uint8_t>& data);
    AllParams all_params_from_cache() const;

    Sender& _sender;
    MavlinkMessageHandler& _message_handler;
    TimeoutHandler& _timeout_handler;
    TimeoutSCallback _timeout_s_callback;
    AutopilotCallback _autopilot_callback;
    uint32_t _target_system_id = 0;
    uint8_t _target_component_id = MAV_COMP_ID_AUTOPILOT1;
    bool _use_extended = false;

    // These are specific depending on the work item type
    std::deque<std::shared_ptr<WorkItem>> _work_queue{};
    asio::io_context& _io_context;
    TimeoutHandler::Cookie _timeout_cookie{};

    MavlinkParameterCache _param_cache{};

    PackedParamsDownloader _packed_params_downloader{};
    bool _packed_params_unsupported{false};
    std::optional<FileCache> _disk_cache{};
    std::filesystem::path _disk_cache_directory{};
    static constexpr int _disk_cache_max_files = 20;

    bool _parameter_debugging = false;

    // Validate if the response matches what was given in the work queue
    static bool validate_id_or_index(
        const std::variant<std::string, int16_t>& original,
        const std::string& param_id,
        int16_t param_index);
};

} // namespace mavsdk
