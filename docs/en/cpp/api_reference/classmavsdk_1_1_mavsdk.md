# mavsdk::Mavsdk Class Reference
`#include: mavsdk.hpp`

----


This is the main class of MAVSDK (a MAVLink API Library). 


It is used to discover vehicles and manage active connections.


An instance of this class must be created and kept alive in order to use the library. The instance can be destroyed after use in order to break connections and release all resources. 


## Data Structures


struct [ConnectionError](structmavsdk_1_1_mavsdk_1_1_connection_error.md)

struct [Configuration](classmavsdk_1_1_mavsdk_1_1_configuration.md)

struct [MavlinkMessage](structmavsdk_1_1_mavsdk_1_1_mavlink_message.md)

## Public Types


Type | Description
--- | ---
[Handle](classmavsdk_1_1_handle.md)<> [ConnectionHandle](#classmavsdk_1_1_mavsdk_1a1b16edeae47af0815b3267c9075f6a8f) | [Handle](classmavsdk_1_1_handle.md) type to remove a connection.
std::function< void([ConnectionError](structmavsdk_1_1_mavsdk_1_1_connection_error.md))> [ConnectionErrorCallback](#classmavsdk_1_1_mavsdk_1ac71d182538bee6fb3ab007edafac5d5f) | 
[Handle](classmavsdk_1_1_handle.md)< [ConnectionError](structmavsdk_1_1_mavsdk_1_1_connection_error.md) > [ConnectionErrorHandle](#classmavsdk_1_1_mavsdk_1aeb442a462d03662e4c152509fd0c203b) | [Handle](classmavsdk_1_1_handle.md) type to remove a connection error subscription.
std::function< void(std::optional< std::shared_ptr< [System](classmavsdk_1_1_system.md) > >)> [FirstAutopilotCallback](#classmavsdk_1_1_mavsdk_1a20280a8f4561c43c216efb6a82c96afe) | Callback type for first_autopilot_async.
[Handle](classmavsdk_1_1_handle.md)< std::optional< std::shared_ptr< [System](classmavsdk_1_1_system.md) > > > [FirstAutopilotHandle](#classmavsdk_1_1_mavsdk_1ae43e5685986182b29f635dedad696ad9) | [Handle](classmavsdk_1_1_handle.md) type to cancel first_autopilot_async.
std::function< void()> [NewSystemCallback](#classmavsdk_1_1_mavsdk_1a7a283c6a75e852a56be4c5862f8a3fab) | Callback type discover and timeout notifications.
[Handle](classmavsdk_1_1_handle.md)<> [NewSystemHandle](#classmavsdk_1_1_mavsdk_1ae0727f2bed9cbf276d161ada0a432b8c) | [Handle](classmavsdk_1_1_handle.md) type to unsubscribe from subscribe_on_new_system.
[Handle](classmavsdk_1_1_handle.md)< bool([MavlinkMessage](structmavsdk_1_1_mavsdk_1_1_mavlink_message.md))> [InterceptJsonHandle](#classmavsdk_1_1_mavsdk_1a3b40ae4fd8af4c4419b61f0ad955812f) | [Handle](classmavsdk_1_1_handle.md) for intercepting messages.
std::function< bool([MavlinkMessage](structmavsdk_1_1_mavsdk_1_1_mavlink_message.md))> [InterceptJsonCallback](#classmavsdk_1_1_mavsdk_1a17923db3b1504e911487729114b68f48) | Callback type for intercepting messages.
std::function< void(const char *bytes, size_t length)> [RawBytesCallback](#classmavsdk_1_1_mavsdk_1acb5be9a1be97d251387ffe87ae8b9eb0) | Callback type for raw bytes subscriptions.
[Handle](classmavsdk_1_1_handle.md)< const char *, size_t > [RawBytesHandle](#classmavsdk_1_1_mavsdk_1ac766258f137aa3e8b0dabb5a66435ea1) | [Handle](classmavsdk_1_1_handle.md) type for raw bytes subscriptions.

## Public Member Functions


Type | Name | Description
---: | --- | ---
&nbsp; | [Mavsdk](#classmavsdk_1_1_mavsdk_1ab10a870a7b8d1f8dae5c53c23c3fc596) ()=delete | Default constructor without configuration, no longer recommended.
&nbsp; | [Mavsdk](#classmavsdk_1_1_mavsdk_1a02b160aa2717f7064d2517e00065e6ac) ([Configuration](classmavsdk_1_1_mavsdk_1_1_configuration.md) configuration) | Constructor with configuration.
&nbsp; | [~Mavsdk](#classmavsdk_1_1_mavsdk_1ac1549f715d6857711b9b9e364a4ca351) () | Destructor.
std::string | [version](#classmavsdk_1_1_mavsdk_1a8fdb97695762d06fd2bccfc6309943fa) () const | Returns the version of MAVSDK.
[ConnectionResult](namespacemavsdk.md#namespacemavsdk_1a0bad93f6d037051ac3906a0bcc09f992) | [add_any_connection](#classmavsdk_1_1_mavsdk_1a405041a5043c610c86540de090626d97) (const std::string & connection_url, [ForwardingOption](namespacemavsdk.md#namespacemavsdk_1a7066729108eae8a605d4dd169e4581b9) forwarding_option=ForwardingOption::ForwardingOff) | Adds Connection via URL.
std::pair< [ConnectionResult](namespacemavsdk.md#namespacemavsdk_1a0bad93f6d037051ac3906a0bcc09f992), [ConnectionHandle](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1a1b16edeae47af0815b3267c9075f6a8f) > | [add_any_connection_with_handle](#classmavsdk_1_1_mavsdk_1ad12297d30ec1bbe4750f7cf4efbbed57) (const std::string & connection_url, [ForwardingOption](namespacemavsdk.md#namespacemavsdk_1a7066729108eae8a605d4dd169e4581b9) forwarding_option=ForwardingOption::ForwardingOff) | Adds Connection via URL Additionally returns a handle to remove the connection later.
void | [remove_connection](#classmavsdk_1_1_mavsdk_1a23cf630bb123aa53b0e99c6bd83ad013) ([ConnectionHandle](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1a1b16edeae47af0815b3267c9075f6a8f) handle) |
[ConnectionErrorHandle](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1aeb442a462d03662e4c152509fd0c203b) | [subscribe_connection_errors](#classmavsdk_1_1_mavsdk_1a8f50fffac65a35857a88da2fd42f9c54) ([ConnectionErrorCallback](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1ac71d182538bee6fb3ab007edafac5d5f) callback) |
void | [unsubscribe_connection_errors](#classmavsdk_1_1_mavsdk_1a377ec6517ee75981ceb2f26b30e59fbd) ([ConnectionErrorHandle](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1aeb442a462d03662e4c152509fd0c203b) handle) |
std::vector< std::shared_ptr< [System](classmavsdk_1_1_system.md) > > | [systems](#classmavsdk_1_1_mavsdk_1aca9c72b300d384341b00ff9ba2c6e5c5) () const | Get a vector of systems which have been discovered or set-up.
std::optional< std::shared_ptr< [System](classmavsdk_1_1_system.md) > > | [first_autopilot](#classmavsdk_1_1_mavsdk_1aa1bcb865693dbd140478e75ce58699b7) (double timeout_s)const | Get the first autopilot that has been discovered.
[FirstAutopilotHandle](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1ae43e5685986182b29f635dedad696ad9) | [first_autopilot_async](#classmavsdk_1_1_mavsdk_1a2b4a83eefa152e4b78fc54166715cd65) (double timeout_s, const [FirstAutopilotCallback](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1a20280a8f4561c43c216efb6a82c96afe) & callback) | Wait for the first autopilot without blocking.
void | [cancel_first_autopilot](#classmavsdk_1_1_mavsdk_1a48381c8a2bd28f53c04237496ebfe341) ([FirstAutopilotHandle](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1ae43e5685986182b29f635dedad696ad9) handle) | Cancel waiting for the first autopilot.
void | [set_configuration](#classmavsdk_1_1_mavsdk_1acaeea86253493dc15b6540d2100a1b86) ([Configuration](classmavsdk_1_1_mavsdk_1_1_configuration.md) configuration) | Set [Configuration](classmavsdk_1_1_mavsdk_1_1_configuration.md) of SDK.
bool | [set_heartbeat_watchdog_timeout_s](#classmavsdk_1_1_mavsdk_1a83a387c399355c2fa541e7992b591ca8) (double timeout_s) | Set the heartbeat watchdog timeout at runtime.
void | [set_timeout_s](#classmavsdk_1_1_mavsdk_1a765f37b61462addcfd961e720585d2c6) (double timeout_s) | Set timeout of MAVLink transfers.
void | [set_heartbeat_timeout_s](#classmavsdk_1_1_mavsdk_1afbab63cf2a795e4ca7262836d5fe4b46) (double timeout_s) | Set heartbeat timeout.
double | [get_heartbeat_timeout_s](#classmavsdk_1_1_mavsdk_1a6179b858f74415251ef43da11bc6edbc) () const | Get heartbeat timeout.
void | [enable_signing](#classmavsdk_1_1_mavsdk_1af2bf87e10970adc04d04d7244246ffb6) (const std::array< uint8_t, [SIGNING_KEY_LENGTH](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1acf914031f4b0503bd8829fd086e89be0) > & secret_key) | Enable MAVLink 2 message signing with the given secret key.
void | [disable_signing](#classmavsdk_1_1_mavsdk_1ac35dd556e9f45f5256e7fbbe2089d78f) () | Disable MAVLink 2 message signing.
bool | [is_signing_enabled](#classmavsdk_1_1_mavsdk_1a8bf343c2c7b55d05374d8b7f0d2f924f) () const | Whether MAVLink 2 message signing is enabled.
void | [feed_heartbeat_watchdog](#classmavsdk_1_1_mavsdk_1ad786bca001160944e8321355a816fe90) () | Feed the heartbeat watchdog.
void | [set_callback_executor](#classmavsdk_1_1_mavsdk_1a5de0ff39a51efe3b235fe022e6b58034) (std::function< void(std::function< void()>)> executor) | Set a custom callback executor.
[NewSystemHandle](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1ae0727f2bed9cbf276d161ada0a432b8c) | [subscribe_on_new_system](#classmavsdk_1_1_mavsdk_1a5b7c958ad2e4529dc7b950ab26618575) (const [NewSystemCallback](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1a7a283c6a75e852a56be4c5862f8a3fab) & callback) | Get notification about a change in systems.
void | [unsubscribe_on_new_system](#classmavsdk_1_1_mavsdk_1ad7f77f1295a700ee73cccc345019c1ff) ([NewSystemHandle](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1ae0727f2bed9cbf276d161ada0a432b8c) handle) | unsubscribe from subscribe_on_new_system.
std::shared_ptr< [ServerComponent](classmavsdk_1_1_server_component.md) > | [server_component](#classmavsdk_1_1_mavsdk_1a693a2f665c35d6b01d6144819d353280) (unsigned instance=0) | Get server component with default type of [Mavsdk](classmavsdk_1_1_mavsdk.md) instance.
std::shared_ptr< [ServerComponent](classmavsdk_1_1_server_component.md) > | [server_component_by_type](#classmavsdk_1_1_mavsdk_1a547fc7e18434473ea3e0e51ab3305abb) ([ComponentType](namespacemavsdk.md#namespacemavsdk_1a20fe7f7c8312779a187017111bf33d12) component_type, unsigned instance=0) | Get server component by a high level type.
std::shared_ptr< [ServerComponent](classmavsdk_1_1_server_component.md) > | [server_component_by_id](#classmavsdk_1_1_mavsdk_1adef7d0d7422bcddbda629a404fb33ae2) (uint8_t component_id) | Get server component by the low MAVLink component ID.
[InterceptJsonHandle](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1a3b40ae4fd8af4c4419b61f0ad955812f) | [subscribe_incoming_messages_json](#classmavsdk_1_1_mavsdk_1a722fce6f1abe8337721dde710b5b40d7) (const [InterceptJsonCallback](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1a17923db3b1504e911487729114b68f48) & callback) | Intercept incoming messages as JSON.
void | [unsubscribe_incoming_messages_json](#classmavsdk_1_1_mavsdk_1a4be244c38939cb517c2061baf4d43386) ([InterceptJsonHandle](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1a3b40ae4fd8af4c4419b61f0ad955812f) handle) | Unsubscribe from incoming messages as JSON.
[InterceptJsonHandle](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1a3b40ae4fd8af4c4419b61f0ad955812f) | [subscribe_outgoing_messages_json](#classmavsdk_1_1_mavsdk_1a58f85b2f74a32404a8e975feefed8f47) (const [InterceptJsonCallback](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1a17923db3b1504e911487729114b68f48) & callback) | Intercept outgoing messages as JSON.
void | [unsubscribe_outgoing_messages_json](#classmavsdk_1_1_mavsdk_1aa3a490358db87cfed617cdad902bb753) ([InterceptJsonHandle](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1a3b40ae4fd8af4c4419b61f0ad955812f) handle) | Unsubscribe from outgoing messages as JSON.
DEPRECATED void | [intercept_incoming_messages_async](#classmavsdk_1_1_mavsdk_1a4a6e5997a4e46c965bf287f9350fa44b) (std::function< bool(mavlink_message_t &)> callback) | Intercept incoming messages.
bool | [start_tlog_recording](#classmavsdk_1_1_mavsdk_1af8ed201951f4b264a864217c5e5db5c1) (const std::string & path) | Start recording all incoming and outgoing MAVLink traffic to a .tlog file.
void | [stop_tlog_recording](#classmavsdk_1_1_mavsdk_1a507d9f58439233b5ddd3d5d1ba30bc0c) () | Stop recording and close the .tlog file.
DEPRECATED void | [intercept_outgoing_messages_async](#classmavsdk_1_1_mavsdk_1a8c9df4be715d1ec5f8113d232a189e5b) (std::function< bool(mavlink_message_t &)> callback) | Intercept outgoing messages.
void | [pass_received_raw_bytes](#classmavsdk_1_1_mavsdk_1a65329315ac07bae110839d9e054fbc05) (const char * bytes, size_t length) | Pass received raw MAVLink bytes.
[RawBytesHandle](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1ac766258f137aa3e8b0dabb5a66435ea1) | [subscribe_raw_bytes_to_be_sent](#classmavsdk_1_1_mavsdk_1a116e9bab0efdf7ec90866107ef517b20) ([RawBytesCallback](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1acb5be9a1be97d251387ffe87ae8b9eb0) callback) | Subscribe to raw bytes to be sent.
void | [unsubscribe_raw_bytes_to_be_sent](#classmavsdk_1_1_mavsdk_1af6ec813a9728f4258056fa1f5d399eb1) ([RawBytesHandle](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1ac766258f137aa3e8b0dabb5a66435ea1) handle) | Unsubscribe from raw bytes to be sent.

## Static Public Attributes


static std::size_t [SIGNING_KEY_LENGTH](#classmavsdk_1_1_mavsdk_1acf914031f4b0503bd8829fd086e89be0) = 32 - Length of a MAVLink signing key in bytes.


## Constructor & Destructor Documentation


### Mavsdk() {#classmavsdk_1_1_mavsdk_1ab10a870a7b8d1f8dae5c53c23c3fc596}
```cpp
mavsdk::Mavsdk::Mavsdk()=delete
```


Default constructor without configuration, no longer recommended.

::: info
This has been removed because MAVSDK used to identify itself as a ground station by default which isn't always the safest choice. For instance, when MAVSDK is used on a companion computer (set as a ground station) it means that the appropriate failsafe doesn't trigger.
:::

### Mavsdk() {#classmavsdk_1_1_mavsdk_1a02b160aa2717f7064d2517e00065e6ac}
```cpp
mavsdk::Mavsdk::Mavsdk(Configuration configuration)
```


Constructor with configuration.


**Parameters**

* [Configuration](classmavsdk_1_1_mavsdk_1_1_configuration.md) **configuration** - [Configuration](classmavsdk_1_1_mavsdk_1_1_configuration.md) to use in MAVSDK instance.

### ~Mavsdk() {#classmavsdk_1_1_mavsdk_1ac1549f715d6857711b9b9e364a4ca351}
```cpp
mavsdk::Mavsdk::~Mavsdk()
```


Destructor.

Disconnects all connected vehicles and releases all resources. Any active .tlog recording is automatically stopped and flushed.

## Member Typdef Documentation


### typedef ConnectionHandle {#classmavsdk_1_1_mavsdk_1a1b16edeae47af0815b3267c9075f6a8f}

```cpp
using mavsdk::Mavsdk::ConnectionHandle =  Handle<>
```


[Handle](classmavsdk_1_1_handle.md) type to remove a connection.


### typedef ConnectionErrorCallback {#classmavsdk_1_1_mavsdk_1ac71d182538bee6fb3ab007edafac5d5f}

```cpp
using mavsdk::Mavsdk::ConnectionErrorCallback =  std::function<void(ConnectionError)>
```


Connection Error callback type

### typedef ConnectionErrorHandle {#classmavsdk_1_1_mavsdk_1aeb442a462d03662e4c152509fd0c203b}

```cpp
using mavsdk::Mavsdk::ConnectionErrorHandle =  Handle<ConnectionError>
```


[Handle](classmavsdk_1_1_handle.md) type to remove a connection error subscription.


### typedef FirstAutopilotCallback {#classmavsdk_1_1_mavsdk_1a20280a8f4561c43c216efb6a82c96afe}

```cpp
using mavsdk::Mavsdk::FirstAutopilotCallback =  std::function<void(std::optional<std::shared_ptr<System>>)>
```


Callback type for first_autopilot_async.

Receives the autopilot system, or nothing if none was discovered within the timeout.

### typedef FirstAutopilotHandle {#classmavsdk_1_1_mavsdk_1ae43e5685986182b29f635dedad696ad9}

```cpp
using mavsdk::Mavsdk::FirstAutopilotHandle =  Handle<std::optional<std::shared_ptr<System>>>
```


[Handle](classmavsdk_1_1_handle.md) type to cancel first_autopilot_async.


### typedef NewSystemCallback {#classmavsdk_1_1_mavsdk_1a7a283c6a75e852a56be4c5862f8a3fab}

```cpp
using mavsdk::Mavsdk::NewSystemCallback =  std::function<void()>
```


Callback type discover and timeout notifications.


### typedef NewSystemHandle {#classmavsdk_1_1_mavsdk_1ae0727f2bed9cbf276d161ada0a432b8c}

```cpp
using mavsdk::Mavsdk::NewSystemHandle =  Handle<>
```


[Handle](classmavsdk_1_1_handle.md) type to unsubscribe from subscribe_on_new_system.


### typedef InterceptJsonHandle {#classmavsdk_1_1_mavsdk_1a3b40ae4fd8af4c4419b61f0ad955812f}

```cpp
using mavsdk::Mavsdk::InterceptJsonHandle =  Handle<bool(MavlinkMessage)>
```


[Handle](classmavsdk_1_1_handle.md) for intercepting messages.


### typedef InterceptJsonCallback {#classmavsdk_1_1_mavsdk_1a17923db3b1504e911487729114b68f48}

```cpp
using mavsdk::Mavsdk::InterceptJsonCallback =  std::function<bool(MavlinkMessage)>
```


Callback type for intercepting messages.


### typedef RawBytesCallback {#classmavsdk_1_1_mavsdk_1acb5be9a1be97d251387ffe87ae8b9eb0}

```cpp
using mavsdk::Mavsdk::RawBytesCallback =  std::function<void(const char* bytes, size_t length)>
```


Callback type for raw bytes subscriptions.


### typedef RawBytesHandle {#classmavsdk_1_1_mavsdk_1ac766258f137aa3e8b0dabb5a66435ea1}

```cpp
using mavsdk::Mavsdk::RawBytesHandle =  Handle<const char*, size_t>
```


[Handle](classmavsdk_1_1_handle.md) type for raw bytes subscriptions.


## Member Function Documentation


### version() {#classmavsdk_1_1_mavsdk_1a8fdb97695762d06fd2bccfc6309943fa}
```cpp
std::string mavsdk::Mavsdk::version() const
```


Returns the version of MAVSDK.

Note, you're not supposed to request the version too many times.

**Returns**

&emsp;std::string - A string containing the version.

### add_any_connection() {#classmavsdk_1_1_mavsdk_1a405041a5043c610c86540de090626d97}
```cpp
ConnectionResult mavsdk::Mavsdk::add_any_connection(const std::string &connection_url, ForwardingOption forwarding_option=ForwardingOption::ForwardingOff)
```


Adds Connection via URL.

Supports connection: Serial, TCP or UDP. Connection URL format should be:


<ul>
<li><p>UDP in (server): udpin://our_ip:port</p>
</li>
<li><p>UDP out (client): udpout://remote_ip:port</p>
</li>
<li><p>TCP in (server): tcpin://our_ip:port</p>
</li>
<li><p>TCP out (client): tcpout://remote_ip:port</p>
</li>
<li><p>Serial: serial://dev_node:baudrate</p>
</li>
<li><p>Serial with flow control: serial_flowcontrol://dev_node:baudrate</p>
</li>
</ul>


For UDP in and TCP in (as server), our IP can be set to:
<ul>
<li><p>0.0.0.0: listen on all interfaces</p>
</li>
<li><p>127.0.0.1: listen on loopback (local) interface only</p>
</li>
<li><p>Our IP: (e.g. 192.168.1.12): listen only on the network interface with this IP.</p>
</li>
</ul>


For UDP out and TCP out, the IP needs to be set to the remote IP, where the MAVLink messages are to be sent to.

**Parameters**

* const std::string& **connection_url** - connection URL string.
* [ForwardingOption](namespacemavsdk.md#namespacemavsdk_1a7066729108eae8a605d4dd169e4581b9) **forwarding_option** - message forwarding option (when multiple interfaces are used).

**Returns**

&emsp;[ConnectionResult](namespacemavsdk.md#namespacemavsdk_1a0bad93f6d037051ac3906a0bcc09f992) - The result of adding the connection.

### add_any_connection_with_handle() {#classmavsdk_1_1_mavsdk_1ad12297d30ec1bbe4750f7cf4efbbed57}
```cpp
std::pair< ConnectionResult, ConnectionHandle > mavsdk::Mavsdk::add_any_connection_with_handle(const std::string &connection_url, ForwardingOption forwarding_option=ForwardingOption::ForwardingOff)
```


Adds Connection via URL Additionally returns a handle to remove the connection later.

Supports connection: Serial, TCP or UDP. Connection URL format should be:


<ul>
<li><p>UDP in (server): udpin://our_ip:port</p>
</li>
<li><p>UDP out (client): udpout://remote_ip:port</p>
</li>
<li><p>TCP in (server): tcpin://our_ip:port</p>
</li>
<li><p>TCP out (client): tcpout://remote_ip:port</p>
</li>
<li><p>Serial: serial://dev_node:baudrate</p>
</li>
<li><p>Serial with flow control: serial_flowcontrol://dev_node:baudrate</p>
</li>
</ul>


For UDP in and TCP in (as server), our IP can be set to:
<ul>
<li><p>0.0.0.0: listen on all interfaces</p>
</li>
<li><p>127.0.0.1: listen on loopback (local) interface only</p>
</li>
<li><p>Our IP: (e.g. 192.168.1.12): listen only on the network interface with this IP.</p>
</li>
</ul>


For UDP out and TCP out, the IP needs to be set to the remote IP, where the MAVLink messages are to be sent to.

**Parameters**

* const std::string& **connection_url** - connection URL string.
* [ForwardingOption](namespacemavsdk.md#namespacemavsdk_1a7066729108eae8a605d4dd169e4581b9) **forwarding_option** - message forwarding option (when multiple interfaces are used).

**Returns**

&emsp;std::pair< [ConnectionResult](namespacemavsdk.md#namespacemavsdk_1a0bad93f6d037051ac3906a0bcc09f992), [ConnectionHandle](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1a1b16edeae47af0815b3267c9075f6a8f) > - A pair containing the result of adding the connection as well as a handle to remove it later.

### remove_connection() {#classmavsdk_1_1_mavsdk_1a23cf630bb123aa53b0e99c6bd83ad013}
```cpp
void mavsdk::Mavsdk::remove_connection(ConnectionHandle handle)
```


Remove connection again.

**Parameters**

* [ConnectionHandle](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1a1b16edeae47af0815b3267c9075f6a8f) **handle** - [Handle](classmavsdk_1_1_handle.md) returned when connection was added.

### subscribe_connection_errors() {#classmavsdk_1_1_mavsdk_1a8f50fffac65a35857a88da2fd42f9c54}
```cpp
ConnectionErrorHandle mavsdk::Mavsdk::subscribe_connection_errors(ConnectionErrorCallback callback)
```


Subscribe to connection errors.


This will trigger when messages fail to be sent which can help diagnosing network interfaces or serial devices disappearing.


Usually, an error will require to remove a connection and add it fresh.

**Parameters**

* [ConnectionErrorCallback](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1ac71d182538bee6fb3ab007edafac5d5f) **callback** - Callback to subscribe.

**Returns**

&emsp;[ConnectionErrorHandle](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1aeb442a462d03662e4c152509fd0c203b) - [Handle](classmavsdk_1_1_handle.md) to unsubscribe again.

### unsubscribe_connection_errors() {#classmavsdk_1_1_mavsdk_1a377ec6517ee75981ceb2f26b30e59fbd}
```cpp
void mavsdk::Mavsdk::unsubscribe_connection_errors(ConnectionErrorHandle handle)
```


Unsubscribe from connection errors.

**Parameters**

* [ConnectionErrorHandle](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1aeb442a462d03662e4c152509fd0c203b) **handle** - [Handle](classmavsdk_1_1_handle.md) to unsubscribe.

### systems() {#classmavsdk_1_1_mavsdk_1aca9c72b300d384341b00ff9ba2c6e5c5}
```cpp
std::vector< std::shared_ptr< System > > mavsdk::Mavsdk::systems() const
```


Get a vector of systems which have been discovered or set-up.

::: info
The returned [System](classmavsdk_1_1_system.md) must not outlive this [Mavsdk](classmavsdk_1_1_mavsdk.md) instance. It holds a reference back into it, so using a [System](classmavsdk_1_1_system.md) after its [Mavsdk](classmavsdk_1_1_mavsdk.md) is gone is a use-after-free, and so is merely letting it be destroyed. The same applies to any plugin constructed from it.
:::

**Returns**

&emsp;std::vector< std::shared_ptr< [System](classmavsdk_1_1_system.md) > > - The vector of systems which are available.

### first_autopilot() {#classmavsdk_1_1_mavsdk_1aa1bcb865693dbd140478e75ce58699b7}
```cpp
std::optional< std::shared_ptr< System > > mavsdk::Mavsdk::first_autopilot(double timeout_s) const
```


Get the first autopilot that has been discovered.

::: info
This requires a MAVLink component with component ID 1 sending heartbeats.
:::


::: info
The returned [System](classmavsdk_1_1_system.md) must not outlive this [Mavsdk](classmavsdk_1_1_mavsdk.md) instance. It holds a reference back into it, so using a [System](classmavsdk_1_1_system.md) after its [Mavsdk](classmavsdk_1_1_mavsdk.md) is gone is a use-after-free, and so is merely letting it be destroyed. The same applies to any plugin constructed from it.
:::

**Parameters**

* double **timeout_s** - A timeout in seconds. A timeout of 0 will not wait and return immediately. A negative timeout will wait forever.

**Returns**

&emsp;std::optional< std::shared_ptr< [System](classmavsdk_1_1_system.md) > > - A system or nothing if nothing was discovered within the timeout.

### first_autopilot_async() {#classmavsdk_1_1_mavsdk_1a2b4a83eefa152e4b78fc54166715cd65}
```cpp
FirstAutopilotHandle mavsdk::Mavsdk::first_autopilot_async(double timeout_s, const FirstAutopilotCallback &callback)
```


Wait for the first autopilot without blocking.

The non-blocking version of [first_autopilot()](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1aa1bcb865693dbd140478e75ce58699b7). The callback is called exactly once, with the first autopilot that has been discovered, or with nothing once the timeout expires. It is never called from within this function, even if an autopilot has already been discovered.


Unless cancelled: after [cancel_first_autopilot()](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1a48381c8a2bd28f53c04237496ebfe341) it is not called anymore. If this [Mavsdk](classmavsdk_1_1_mavsdk.md) instance is destroyed while still waiting, the callback is not called either.


::: info
This requires a MAVLink component with component ID 1 sending heartbeats.
:::


::: info
The same lifetime rule as for [first_autopilot()](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1aa1bcb865693dbd140478e75ce58699b7) applies to the [System](classmavsdk_1_1_system.md) passed to the callback.
:::

**Parameters**

* double **timeout_s** - A timeout in seconds. A timeout of 0 checks once without waiting. A negative timeout will wait forever.
* const [FirstAutopilotCallback](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1a20280a8f4561c43c216efb6a82c96afe)& **callback** - Callback to receive the result.

**Returns**

&emsp;[FirstAutopilotHandle](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1ae43e5685986182b29f635dedad696ad9) - A handle to cancel the wait.

### cancel_first_autopilot() {#classmavsdk_1_1_mavsdk_1a48381c8a2bd28f53c04237496ebfe341}
```cpp
void mavsdk::Mavsdk::cancel_first_autopilot(FirstAutopilotHandle handle)
```


Cancel waiting for the first autopilot.

After this returns, the callback passed to [first_autopilot_async()](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1a2b4a83eefa152e4b78fc54166715cd65) is neither running nor going to run, so whatever it captured can be released. Cancelling a wait that has already completed, or cancelling twice, does nothing.

**Parameters**

* [FirstAutopilotHandle](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1ae43e5685986182b29f635dedad696ad9) **handle** - [Handle](classmavsdk_1_1_handle.md) from first_autopilot_async.

### set_configuration() {#classmavsdk_1_1_mavsdk_1acaeea86253493dc15b6540d2100a1b86}
```cpp
void mavsdk::Mavsdk::set_configuration(Configuration configuration)
```


Set [Configuration](classmavsdk_1_1_mavsdk_1_1_configuration.md) of SDK.

The default configuration is `Configuration::GroundStation` The configuration is used in order to set the MAVLink system ID, the component ID, as well as the MAV_TYPE accordingly.

**Parameters**

* [Configuration](classmavsdk_1_1_mavsdk_1_1_configuration.md) **configuration** - [Configuration](classmavsdk_1_1_mavsdk_1_1_configuration.md) chosen.

### set_heartbeat_watchdog_timeout_s() {#classmavsdk_1_1_mavsdk_1a83a387c399355c2fa541e7992b591ca8}
```cpp
bool mavsdk::Mavsdk::set_heartbeat_watchdog_timeout_s(double timeout_s)
```


Set the heartbeat watchdog timeout at runtime.

When set to a value greater than 0, the periodic heartbeats sent by MAVSDK are only sent as long as [feed_heartbeat_watchdog()](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1ad786bca001160944e8321355a816fe90) keeps being called at least once per timeout period. Enabling or changing the timeout stops any running heartbeats until the watchdog is fed.


When set to 0, the watchdog is disabled and heartbeats follow the usual policy (always_send_heartbeats or a connected system).


This is an alternative to configuring the watchdog via [Configuration::set_heartbeat_watchdog_timeout_s()](classmavsdk_1_1_mavsdk_1_1_configuration.md#classmavsdk_1_1_mavsdk_1_1_configuration_1a53bdc9285ca6687487c18fed28b30dd2) at startup.

**Parameters**

* double **timeout_s** - Timeout in seconds: 0 (disabled) or at least 2.

**Returns**

&emsp;bool - true if the value was accepted, false if it was rejected (invalid values are ignored and the previous value kept).

### set_timeout_s() {#classmavsdk_1_1_mavsdk_1a765f37b61462addcfd961e720585d2c6}
```cpp
void mavsdk::Mavsdk::set_timeout_s(double timeout_s)
```


Set timeout of MAVLink transfers.

The default timeout used is generally DEFAULT_SERIAL_BAUDRATE (0.5 seconds) seconds. If MAVSDK is used on the same host this timeout can be reduced, while if MAVSDK has to communicate over links with high latency it might need to be increased to prevent timeouts.


This value is a lower bound: MAVSDK measures the round-trip time to each autopilot using MAVLink TIMESYNC and increases the timeout for that system automatically if the link is slower than the configured value allows for. This happens whether or not timesync is enabled.

**Parameters**

* double **timeout_s** - 

### set_heartbeat_timeout_s() {#classmavsdk_1_1_mavsdk_1afbab63cf2a795e4ca7262836d5fe4b46}
```cpp
void mavsdk::Mavsdk::set_heartbeat_timeout_s(double timeout_s)
```


Set heartbeat timeout.

The default heartbeat timeout is 3 seconds. If no heartbeat is received within this time, the system is considered disconnected.

**Parameters**

* double **timeout_s** - Timeout in seconds.

### get_heartbeat_timeout_s() {#classmavsdk_1_1_mavsdk_1a6179b858f74415251ef43da11bc6edbc}
```cpp
double mavsdk::Mavsdk::get_heartbeat_timeout_s() const
```


Get heartbeat timeout.


**Returns**

&emsp;double - Timeout in seconds.

### enable_signing() {#classmavsdk_1_1_mavsdk_1af2bf87e10970adc04d04d7244246ffb6}
```cpp
void mavsdk::Mavsdk::enable_signing(const std::array< uint8_t, SIGNING_KEY_LENGTH > &secret_key)
```


Enable MAVLink 2 message signing with the given secret key.

Once enabled, all outgoing MAVLink 2 messages are signed, and incoming messages without a valid signature are dropped, including HEARTBEAT and RADIO_STATUS: a system that doesn't sign with the same key is not discovered. Dropped messages are not forwarded either.


Enabling it again with the same key while it is enabled keeps the replay protection state. A different key, or enabling it after [disable_signing()](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1ac35dd556e9f45f5256e7fbbe2089d78f), starts over.


The key applies to all connections. It is not stored, so it has to be set again on each start. Setting the key on the vehicle (e.g. with SETUP_SIGNING) is up to the application.


See [https://mavlink.io/en/guide/message_signing.html](https://mavlink.io/en/guide/message_signing.html)

**Parameters**

* const std::array< uint8_t, [SIGNING_KEY_LENGTH](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1acf914031f4b0503bd8829fd086e89be0) >& **secret_key** - The 32 byte secret key shared with the other systems.

### disable_signing() {#classmavsdk_1_1_mavsdk_1ac35dd556e9f45f5256e7fbbe2089d78f}
```cpp
void mavsdk::Mavsdk::disable_signing()
```


Disable MAVLink 2 message signing.

Outgoing messages are sent unsigned again and incoming messages are accepted whether they are signed or not.

### is_signing_enabled() {#classmavsdk_1_1_mavsdk_1a8bf343c2c7b55d05374d8b7f0d2f924f}
```cpp
bool mavsdk::Mavsdk::is_signing_enabled() const
```


Whether MAVLink 2 message signing is enabled.


**Returns**

&emsp;bool - true if signing is enabled.

### feed_heartbeat_watchdog() {#classmavsdk_1_1_mavsdk_1ad786bca001160944e8321355a816fe90}
```cpp
void mavsdk::Mavsdk::feed_heartbeat_watchdog()
```


Feed the heartbeat watchdog.

Resets the watchdog timer configured with [Configuration::set_heartbeat_watchdog_timeout_s()](classmavsdk_1_1_mavsdk_1_1_configuration.md#classmavsdk_1_1_mavsdk_1_1_configuration_1a53bdc9285ca6687487c18fed28b30dd2), keeping the periodic heartbeats alive for another timeout period. If the watchdog had already expired, this allows heartbeats to resume when the usual heartbeat policy allows them.


Has no effect if no watchdog is configured. A feed remains valid until the timeout elapses; it does not start heartbeats that are off because always_send_heartbeats is unset and no system is connected.

### set_callback_executor() {#classmavsdk_1_1_mavsdk_1a5de0ff39a51efe3b235fe022e6b58034}
```cpp
void mavsdk::Mavsdk::set_callback_executor(std::function< void(std::function< void()>)> executor)
```


Set a custom callback executor.

By default, MAVSDK runs all user callbacks on an internal thread. Setting a custom executor replaces this: the executor function is called for each pending callback, and the internal callback thread is stopped.


The executor is called from MAVSDK's internal work thread, so it must be fast (e.g., just post/queue the callback for later execution).


This is useful for integrating with an existing event loop or ensuring callbacks run on a specific thread.


::: info
When a custom executor is set, blocking/synchronous APIs (e.g., [first_autopilot()](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1aa1bcb865693dbd140478e75ce58699b7), or any sync plugin method) must not be called from the thread that drains the executor queue, as they internally wait for a callback that the blocked thread would need to process. Use async APIs and drain callbacks in your event loop instead, or call sync APIs from a separate thread.
:::

**Parameters**

* std::function< void(std::function< void()>)> **executor** - Function that will be called with each callback to execute. Pass nullptr/empty to revert to the default internal thread.

### subscribe_on_new_system() {#classmavsdk_1_1_mavsdk_1a5b7c958ad2e4529dc7b950ab26618575}
```cpp
NewSystemHandle mavsdk::Mavsdk::subscribe_on_new_system(const NewSystemCallback &callback)
```


Get notification about a change in systems.

This gets called whenever a system is added.

**Parameters**

* const [NewSystemCallback](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1a7a283c6a75e852a56be4c5862f8a3fab)& **callback** - Callback to subscribe.

**Returns**

&emsp;[NewSystemHandle](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1ae0727f2bed9cbf276d161ada0a432b8c) - A handle to unsubscribe again.

### unsubscribe_on_new_system() {#classmavsdk_1_1_mavsdk_1ad7f77f1295a700ee73cccc345019c1ff}
```cpp
void mavsdk::Mavsdk::unsubscribe_on_new_system(NewSystemHandle handle)
```


unsubscribe from subscribe_on_new_system.


**Parameters**

* [NewSystemHandle](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1ae0727f2bed9cbf276d161ada0a432b8c) **handle** - [Handle](classmavsdk_1_1_handle.md) received on subscription.

### server_component() {#classmavsdk_1_1_mavsdk_1a693a2f665c35d6b01d6144819d353280}
```cpp
std::shared_ptr< ServerComponent > mavsdk::Mavsdk::server_component(unsigned instance=0)
```


Get server component with default type of [Mavsdk](classmavsdk_1_1_mavsdk.md) instance.

::: info
The returned [ServerComponent](classmavsdk_1_1_server_component.md) must not outlive this [Mavsdk](classmavsdk_1_1_mavsdk.md) instance. It holds a reference back into it, so using one after its [Mavsdk](classmavsdk_1_1_mavsdk.md) is gone is a use-after-free, and so is merely letting it be destroyed.
:::

**Parameters**

* unsigned **instance** - 

**Returns**

&emsp;std::shared_ptr< [ServerComponent](classmavsdk_1_1_server_component.md) > - A valid shared pointer to a server component if it was successful, an empty pointer otherwise.

### server_component_by_type() {#classmavsdk_1_1_mavsdk_1a547fc7e18434473ea3e0e51ab3305abb}
```cpp
std::shared_ptr< ServerComponent > mavsdk::Mavsdk::server_component_by_type(ComponentType component_type, unsigned instance=0)
```


Get server component by a high level type.

This represents a server component of the MAVSDK instance.

**Parameters**

* [ComponentType](namespacemavsdk.md#namespacemavsdk_1a20fe7f7c8312779a187017111bf33d12) **component_type** - The high level type of the component.
* unsigned **instance** - The instance of the component if there are multiple, starting at 0.

**Returns**

&emsp;std::shared_ptr< [ServerComponent](classmavsdk_1_1_server_component.md) > - A valid shared pointer to a server component if it was successful, an empty pointer otherwise.

### server_component_by_id() {#classmavsdk_1_1_mavsdk_1adef7d0d7422bcddbda629a404fb33ae2}
```cpp
std::shared_ptr< ServerComponent > mavsdk::Mavsdk::server_component_by_id(uint8_t component_id)
```


Get server component by the low MAVLink component ID.

This represents a server component of the MAVSDK instance.

**Parameters**

* uint8_t **component_id** - MAVLink component ID to use

**Returns**

&emsp;std::shared_ptr< [ServerComponent](classmavsdk_1_1_server_component.md) > - A valid shared pointer to a server component if it was successful, an empty pointer otherwise.

### subscribe_incoming_messages_json() {#classmavsdk_1_1_mavsdk_1a722fce6f1abe8337721dde710b5b40d7}
```cpp
InterceptJsonHandle mavsdk::Mavsdk::subscribe_incoming_messages_json(const InterceptJsonCallback &callback)
```


Intercept incoming messages as JSON.

This is a hook that allows to read any messages arriving via the in JSON format.

**Parameters**

* const [InterceptJsonCallback](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1a17923db3b1504e911487729114b68f48)& **callback** - Callback to be called for each incoming message. To drop a message, return 'false' from the callback.

**Returns**

&emsp;[InterceptJsonHandle](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1a3b40ae4fd8af4c4419b61f0ad955812f) - 

### unsubscribe_incoming_messages_json() {#classmavsdk_1_1_mavsdk_1a4be244c38939cb517c2061baf4d43386}
```cpp
void mavsdk::Mavsdk::unsubscribe_incoming_messages_json(InterceptJsonHandle handle)
```


Unsubscribe from incoming messages as JSON.


**Parameters**

* [InterceptJsonHandle](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1a3b40ae4fd8af4c4419b61f0ad955812f) **handle** - 

### subscribe_outgoing_messages_json() {#classmavsdk_1_1_mavsdk_1a58f85b2f74a32404a8e975feefed8f47}
```cpp
InterceptJsonHandle mavsdk::Mavsdk::subscribe_outgoing_messages_json(const InterceptJsonCallback &callback)
```


Intercept outgoing messages as JSON.

3 


This is a hook that allows to read any messages arriving via the in JSON format.

**Parameters**

* const [InterceptJsonCallback](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1a17923db3b1504e911487729114b68f48)& **callback** - Callback to be called for each outgoing message. To drop a message, return 'false' from the callback.

**Returns**

&emsp;[InterceptJsonHandle](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1a3b40ae4fd8af4c4419b61f0ad955812f) - 

### unsubscribe_outgoing_messages_json() {#classmavsdk_1_1_mavsdk_1aa3a490358db87cfed617cdad902bb753}
```cpp
void mavsdk::Mavsdk::unsubscribe_outgoing_messages_json(InterceptJsonHandle handle)
```


Unsubscribe from outgoing messages as JSON.


**Parameters**

* [InterceptJsonHandle](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1a3b40ae4fd8af4c4419b61f0ad955812f) **handle** - 

### intercept_incoming_messages_async() {#classmavsdk_1_1_mavsdk_1a4a6e5997a4e46c965bf287f9350fa44b}
```cpp
DEPRECATED void mavsdk::Mavsdk::intercept_incoming_messages_async(std::function< bool(mavlink_message_t &)> callback)
```


Intercept incoming messages.

This is a hook which allows to change or drop MAVLink messages as they are received before they get forwarded any subscribers.


::: info
This functionality is provided primarily for testing in order to simulate packet drops or actors not adhering to the MAVLink protocols.
:::


::: info
Only available if `MAVSDK_ENABLE_MAVLINK_C_API` is defined before including MAVSDK, because it exposes the MAVLink C types. Use [subscribe_incoming_messages_json](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1a722fce6f1abe8337721dde710b5b40d7) instead.
:::

**Parameters**

* std::function< bool(mavlink_message_t &)> **callback** - Callback to be called for each incoming message. To drop a message, return 'false' from the callback.

**Returns**

&emsp;DEPRECATED void - 

### start_tlog_recording() {#classmavsdk_1_1_mavsdk_1af8ed201951f4b264a864217c5e5db5c1}
```cpp
bool mavsdk::Mavsdk::start_tlog_recording(const std::string &path)
```


Start recording all incoming and outgoing MAVLink traffic to a .tlog file.

A .tlog (telemetry log) is a binary file where each record consists of an 8-byte big-endian microsecond Unix timestamp followed by the raw MAVLink wire packet. The format is compatible with [Mission](classmavsdk_1_1_mission.md) Planner, MAVProxy, and pymavlink.


Recording captures traffic across the entire [Mavsdk](classmavsdk_1_1_mavsdk.md) instance (all connected systems and connections), not per-system. Outgoing messages are recorded once as sent, after interception and signing, even when they go out on several connections. Forwarded messages are recorded only once, as received. If recording is already active it is stopped and restarted with the new file.


The recording is automatically stopped and flushed when the [Mavsdk](classmavsdk_1_1_mavsdk.md) instance is destroyed, so explicit [stop_tlog_recording()](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1a507d9f58439233b5ddd3d5d1ba30bc0c) is optional.

**Parameters**

* const std::string& **path** - Output file path (e.g. "flight.tlog").

**Returns**

&emsp;bool - true if the file was opened successfully, false otherwise.

### stop_tlog_recording() {#classmavsdk_1_1_mavsdk_1a507d9f58439233b5ddd3d5d1ba30bc0c}
```cpp
void mavsdk::Mavsdk::stop_tlog_recording()
```


Stop recording and close the .tlog file.

Does nothing if recording is not active. Automatically called on [Mavsdk](classmavsdk_1_1_mavsdk.md) destruction.

### intercept_outgoing_messages_async() {#classmavsdk_1_1_mavsdk_1a8c9df4be715d1ec5f8113d232a189e5b}
```cpp
DEPRECATED void mavsdk::Mavsdk::intercept_outgoing_messages_async(std::function< bool(mavlink_message_t &)> callback)
```


Intercept outgoing messages.

This is a hook which allows to change or drop MAVLink messages before they are sent.


::: info
This functionality is provided primarily for testing in order to simulate packet drops or actors not adhering to the MAVLink protocols.
:::


::: info
Only available if `MAVSDK_ENABLE_MAVLINK_C_API` is defined before including MAVSDK, because it exposes the MAVLink C types. Use [subscribe_outgoing_messages_json](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1a58f85b2f74a32404a8e975feefed8f47) instead.
:::

**Parameters**

* std::function< bool(mavlink_message_t &)> **callback** - Callback to be called for each outgoing message. To drop a message, return 'false' from the callback.

**Returns**

&emsp;DEPRECATED void - 

### pass_received_raw_bytes() {#classmavsdk_1_1_mavsdk_1a65329315ac07bae110839d9e054fbc05}
```cpp
void mavsdk::Mavsdk::pass_received_raw_bytes(const char *bytes, size_t length)
```


Pass received raw MAVLink bytes.

This allows passing raw MAVLink message bytes into MAVSDK to be processed. The bytes can contain one or more MAVLink messages.


::: info
Before using this, run add_any_connection("raw://")
:::

This goes together with subscribe_raw_bytes_to_be_sent.

**Parameters**

* const char\* **bytes** - Pointer to raw MAVLink message bytes.
* size_t **length** - Number of bytes to send.

### subscribe_raw_bytes_to_be_sent() {#classmavsdk_1_1_mavsdk_1a116e9bab0efdf7ec90866107ef517b20}
```cpp
RawBytesHandle mavsdk::Mavsdk::subscribe_raw_bytes_to_be_sent(RawBytesCallback callback)
```


Subscribe to raw bytes to be sent.

This allows getting MAVLink bytes that need to be sent out.


::: info
Before using this, run add_any_connection("raw://")
:::

This goes together with pass_received_raw_bytes. The bytes contain one mavlink message at a time.

**Parameters**

* [RawBytesCallback](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1acb5be9a1be97d251387ffe87ae8b9eb0) **callback** - Callback to be called with outgoing raw bytes.

**Returns**

&emsp;[RawBytesHandle](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1ac766258f137aa3e8b0dabb5a66435ea1) - [Handle](classmavsdk_1_1_handle.md) to unsubscribe again.

### unsubscribe_raw_bytes_to_be_sent() {#classmavsdk_1_1_mavsdk_1af6ec813a9728f4258056fa1f5d399eb1}
```cpp
void mavsdk::Mavsdk::unsubscribe_raw_bytes_to_be_sent(RawBytesHandle handle)
```


Unsubscribe from raw bytes to be sent.


**Parameters**

* [RawBytesHandle](classmavsdk_1_1_mavsdk.md#classmavsdk_1_1_mavsdk_1ac766258f137aa3e8b0dabb5a66435ea1) **handle** - [Handle](classmavsdk_1_1_handle.md) from subscribe_raw_bytes_to_be_sent.

## Field Documentation


### SIGNING_KEY_LENGTH {#classmavsdk_1_1_mavsdk_1acf914031f4b0503bd8829fd086e89be0}

```cpp
std::size_t mavsdk::Mavsdk::SIGNING_KEY_LENGTH = 32
```


Length of a MAVLink signing key in bytes.

