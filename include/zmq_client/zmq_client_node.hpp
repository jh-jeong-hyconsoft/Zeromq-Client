#ifndef ZMQ_CLIENT_NODE_HPP_
#define ZMQ_CLIENT_NODE_HPP_

#include <rclcpp/rclcpp.hpp>
#include <zmq.hpp>

#include <thread>
#include <queue>
#include <mutex>
#include <condition_variable>
#include <vector>

#include <sensor_msgs/msg/nav_sat_fix.hpp>
#include "scout_msgs/msg/scout_status.hpp"
#include <string>

namespace zmq_client
{

enum class MessageType {
    SCOUT_STATUS,
    NAVSATFIX
};

struct Data {
    MessageType type;
    std::string topic_name;  // ZMQ PUB/SUB에서 사용할 토픽 식별자
    std::vector<uint8_t> serialized_data;
};

class ZmqClientNode : public rclcpp::Node
{
public:
    explicit ZmqClientNode(const rclcpp::NodeOptions & options = rclcpp::NodeOptions());
    virtual ~ZmqClientNode();

private:
    // ScoutStatus Callback
    void ScoutStatus_callback(const scout_msgs::msg::ScoutStatus::SharedPtr msg);
    
    // NavSatFix Callback
    void NavSatFix_callback(const sensor_msgs::msg::NavSatFix::SharedPtr msg);

    // ZMQ 전송 루프 (별도 스레드)
    void zmq_send_loop();

    // parameter 선언 및 초기화 함수
    void declare_and_initialize_parameters();

    // ScoutStatus 구독자
    rclcpp::Subscription<scout_msgs::msg::ScoutStatus>::SharedPtr scoutstatus_sub_;

    // NavSatFix 구독자
    rclcpp::Subscription<sensor_msgs::msg::NavSatFix>::SharedPtr navsatfix_sub_;

    // ZMQ 멤버변수
    zmq::context_t context_;
    zmq::socket_t socket_;

    // 멤버 변수: 스레드 및 동기화
    std::thread zmq_thread_;
    std::queue<Data> data_queue_;
    std::mutex queue_mutex_;
    std::condition_variable data_cond_var_;
    bool running_;
    std::string server_ip_;
    std::string server_port_;
    std::string scoutstatus_topic_;
    std::string navsatfix_topic_;
};

} // namespace zmq_client

#endif // ZMQ_CLIENT_NODE_HPP_