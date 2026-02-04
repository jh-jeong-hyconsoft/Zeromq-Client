# zmq_client

ROS 2 패키지. ZMQ 서버와 통신하며 Scout 로봇 상태 및 센서 데이터를 구독하여 직렬화된 형태로 전송하는 클라이언트 노드.

## 의존성

- ROS 2 (Humble)
- rclcpp, std_msgs, sensor_msgs
- **scout_msgs** (커스텀 메시지 패키지)
- libzmq

## 의존성 설치

### ROS 2 Humble

Ubuntu 22.04 기준. [공식 문서](https://docs.ros.org/en/humble/Installation/Ubuntu-Install-Debians.html)를 참고하여 설치한다.

```bash
sudo apt update
sudo apt install ros-humble-desktop
```

### 빌드 도구 및 ZMQ

```bash
sudo apt install python3-colcon-common-extensions
sudo apt install libzmq3-dev libcppzmq-dev
```

- `libzmq3-dev`: ZeroMQ C 라이브러리
- `libcppzmq-dev`: ZeroMQ C++ 바인딩 (zmq.hpp)

### scout_msgs

워크스페이스 `src/` 아래에 `scout_msgs` 패키지가 있어야 한다. 이 레포에 포함되어 있으면 별도 설치 불필요.

### scout_msgs 사전 빌드 필수

`zmq_client`는 `scout_msgs`에 빌드 시 의존합니다. **반드시 `scout_msgs`를 먼저 빌드한 뒤 `zmq_client`를 빌드**해야 합니다.

같은 워크스페이스에 `scout_msgs`가 있다면 colcon이 의존 순서에 따라 자동으로 처리합니다. 별도 워크스페이스에서 `scout_msgs`를 사용할 경우 해당 워크스페이스를 먼저 빌드하고, `zmq_client` 빌드 전에 해당 install 경로가 `CMAKE_PREFIX_PATH`에 포함되어 있어야 합니다.

## 지원 메시지

| 토픽 식별자  | ROS 2 메시지 타입        | 용도           |
|-------------|--------------------------|----------------|
| scout_status | scout_msgs/ScoutStatus   | Scout 로봇 상태 |
| navsatfix   | sensor_msgs/NavSatFix    | GPS 좌표       |

## 빌드

```bash
# 워크스페이스 루트에서
source /opt/ros/humble/setup.bash
colcon build --packages-select scout_msgs zmq_client
source install/setup.bash
```

## 실행

```bash
ros2 launch zmq_client client.launch.py
```

## 파라미터

`config/param.yaml`:

| 파라미터          | 기본값     | 설명                  |
|------------------|------------|-----------------------|
| server_ip        | 127.0.0.1  | ZMQ 서버 IP           |
| server_port      | 5555       | ZMQ 서버 포트         |
| scoutstatus_topic| /scout_status | ScoutStatus 구독 토픽 |
| navsatfix_topic  | /navsatfix | NavSatFix 구독 토픽   |

---

## 새로운 메시지 추가하기

새 메시지 타입을 추가하려면 zmq_client, (필요 시) scout_msgs, zmq_server 세 곳을 순서대로 수정한다.

### 1. scout_msgs에 새 메시지 추가 (커스텀 메시지인 경우)

표준 메시지(sensor_msgs, std_msgs 등)가 아니라면 `scout_msgs`에 `.msg` 파일을 정의한다.

```bash
# scout_msgs/msg/ 에 .msg 파일 생성
# 예: MyCustom.msg
```

`scout_msgs/CMakeLists.txt`의 `msg_file`에 추가:

```cmake
set(msg_file
  ...
  "msg/MyCustom.msg"   # 추가
)
```

이후 `scout_msgs`를 먼저 빌드한다.

### 2. zmq_client 수정

#### 2.1 MessageType enum 추가 (zmq_client_node.hpp)

```cpp
enum class MessageType {
    SCOUT_STATUS,
    NAVSATFIX,
    MY_CUSTOM   // 추가
};
```

#### 2.2 구독자 및 콜백 선언 (zmq_client_node.hpp)

```cpp
#include "scout_msgs/msg/my_custom.hpp"  // 또는 해당 메시지 헤더

void MyCustom_callback(const scout_msgs::msg::MyCustom::SharedPtr msg);  // 선언

rclcpp::Subscription<scout_msgs::msg::MyCustom>::SharedPtr mycustom_sub_;  // 구독자
std::string mycustom_topic_;  // 토픽 파라미터
```

#### 2.3 package.xml 의존성

`sensor_msgs` 등 표준 메시지가 아니면 `scout_msgs`에 이미 의존하므로 별도 추가 불필요. 새 패키지 의존이 있으면 추가한다.

#### 2.4 CMakeLists.txt

```cmake
find_package(scout_msgs REQUIRED)  # 또는 해당 메시지 패키지

ament_target_dependencies(zmq_client_node
  ...
  scout_msgs
)
```

#### 2.5 파라미터 선언 및 초기화 (zmq_client_node.cpp)

`declare_and_initialize_parameters()`에:

```cpp
this->declare_parameter<std::string>("mycustom_topic", "/my_custom");
mycustom_topic_ = this->get_parameter("mycustom_topic").as_string();
```

#### 2.6 구독 생성 (생성자)

```cpp
mycustom_sub_ = this->create_subscription<scout_msgs::msg::MyCustom>(
    mycustom_topic_, qos,
    std::bind(&ZmqClientNode::MyCustom_callback, this, std::placeholders::_1));
```

#### 2.7 콜백 구현 (zmq_client_node.cpp)

`ScoutStatus_callback` 또는 `NavSatFix_callback` 패턴을 따라 작성:

```cpp
void ZmqClientNode::MyCustom_callback(const scout_msgs::msg::MyCustom::SharedPtr msg) {
    Data data;
    data.type = MessageType::MY_CUSTOM;
    data.topic_name = "my_custom";  // ZMQ에서 토픽 식별자로 사용

    rclcpp::SerializedMessage serialized_msg;
    rclcpp::Serialization<scout_msgs::msg::MyCustom> serializer;
    serializer.serialize_message(msg.get(), &serialized_msg);
    data.serialized_data.assign(
        serialized_msg.get_rcl_serialized_message().buffer,
        serialized_msg.get_rcl_serialized_message().buffer + serialized_msg.get_rcl_serialized_message().buffer_length
    );

    {
        std::lock_guard<std::mutex> lock(queue_mutex_);
        if (data_queue_.size() > 2) data_queue_.pop();
        data_queue_.push(std::move(data));
    }
    data_cond_var_.notify_one();
}
```

#### 2.8 param.yaml에 토픽 추가

```yaml
mycustom_topic: "/my_custom"
```

### 3. zmq_server 수정

ZMQ에서 수신한 직렬화 데이터를 파싱하려면 zmq_server에 파서와 로거를 추가해야 한다. 자세한 절차는 `zmq_server/README.md`의 "새로운 메시지 타입 추가하기"를 참조한다.

- `zmq_server.py`: `self.parsers["my_custom"] = self.parse_my_custom` 및 `parse_my_custom()` 구현
- `logger.py`: `_loggers["my_custom"] = log_my_custom` 및 `log_my_custom()` 구현

CDR 직렬화 포맷에 맞춰 필드 순서와 타입을 맞추는 것이 중요하다.
