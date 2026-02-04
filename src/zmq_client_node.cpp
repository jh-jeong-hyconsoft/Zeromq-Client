#include "zmq_client/zmq_client_node.hpp"
#include <rclcpp/serialized_message.hpp>
#include <rclcpp/serialization.hpp>

namespace zmq_client {

ZmqClientNode::ZmqClientNode(const rclcpp::NodeOptions & options)
: Node("zmq_client_node", options), running_(false) {
    declare_and_initialize_parameters();

    auto qos = rclcpp::QoS(rclcpp::KeepLast(1)).best_effort();
    scoutstatus_sub_ = this->create_subscription<scout_msgs::msg::ScoutStatus>(
        scoutstatus_topic_, qos,
        std::bind(&ZmqClientNode::ScoutStatus_callback, this, std::placeholders::_1));

    navsatfix_sub_ = this->create_subscription<sensor_msgs::msg::NavSatFix>(
        navsatfix_topic_, qos,
        std::bind(&ZmqClientNode::NavSatFix_callback, this, std::placeholders::_1));

    context_ = zmq::context_t(1);
    socket_ = zmq::socket_t(context_, ZMQ_PUB);

    try {
        socket_.connect(("tcp://" + server_ip_ + ":" + server_port_).c_str());
        RCLCPP_INFO(this->get_logger(), "ZMQ Socket connected to tcp://%s:%s", server_ip_.c_str(), server_port_.c_str());
    } catch (const zmq::error_t & e) {
        RCLCPP_ERROR(this->get_logger(), "ZMQ Connection Error: %s", e.what());
    }

    running_ = true;
    zmq_thread_ = std::thread(&ZmqClientNode::zmq_send_loop, this);
}

ZmqClientNode::~ZmqClientNode() {
    running_ = false;
    data_cond_var_.notify_all();
    if (zmq_thread_.joinable()) {
        zmq_thread_.join();
    }
    socket_.close();
    context_.close();
}

void ZmqClientNode::declare_and_initialize_parameters() {
    this->declare_parameter<std::string>("server_ip", "127.0.0.1");
    this->declare_parameter<std::string>("server_port", "5555");
    this->declare_parameter<std::string>("scoutstatus_topic", "/scout_status");
    this->declare_parameter<std::string>("navsatfix_topic", "/navsatfix");

    server_ip_ = this->get_parameter("server_ip").as_string();
    server_port_ = this->get_parameter("server_port").as_string();
    scoutstatus_topic_ = this->get_parameter("scoutstatus_topic").as_string();
    navsatfix_topic_ = this->get_parameter("navsatfix_topic").as_string();
}

void ZmqClientNode::ScoutStatus_callback(const scout_msgs::msg::ScoutStatus::SharedPtr msg) {
    Data data;
    data.type = MessageType::SCOUT_STATUS;
    data.topic_name = "scout_status";
    
    // Serialize ScoutStatus message
    rclcpp::SerializedMessage serialized_msg;
    rclcpp::Serialization<scout_msgs::msg::ScoutStatus> serializer;
    serializer.serialize_message(msg.get(), &serialized_msg);
    
    data.serialized_data.assign(
        serialized_msg.get_rcl_serialized_message().buffer,
        serialized_msg.get_rcl_serialized_message().buffer + serialized_msg.get_rcl_serialized_message().buffer_length
    );

    // Debug: Print serialized data info
    RCLCPP_DEBUG(this->get_logger(), "ScoutStatus serialized: length=%zu", data.serialized_data.size());
    if (data.serialized_data.size() > 0) {
        std::string hex_dump;
        size_t dump_len = std::min(data.serialized_data.size(), size_t(64));
        for (size_t i = 0; i < dump_len; ++i) {
            char hex[4];
            snprintf(hex, sizeof(hex), "%02x ", data.serialized_data[i]);
            hex_dump += hex;
        }
        if (data.serialized_data.size() > 64) {
            hex_dump += "... (total " + std::to_string(data.serialized_data.size()) + " bytes)";
        }
        RCLCPP_DEBUG(this->get_logger(), "ScoutStatus first 64 bytes: %s", hex_dump.c_str());
    }

    {
        std::lock_guard<std::mutex> lock(queue_mutex_);
        if (data_queue_.size() > 2) {
            data_queue_.pop();  // Drop oldest if queue is too long
        }
        data_queue_.push(std::move(data));
    }
    data_cond_var_.notify_one();
}

void ZmqClientNode::NavSatFix_callback(const sensor_msgs::msg::NavSatFix::SharedPtr msg) {
    Data data;
    data.type = MessageType::NAVSATFIX;
    data.topic_name = "navsatfix";
    
    // Serialize NavSatFix message
    rclcpp::SerializedMessage serialized_msg;
    rclcpp::Serialization<sensor_msgs::msg::NavSatFix> serializer;
    serializer.serialize_message(msg.get(), &serialized_msg);
    
    data.serialized_data.assign(
        serialized_msg.get_rcl_serialized_message().buffer,
        serialized_msg.get_rcl_serialized_message().buffer + serialized_msg.get_rcl_serialized_message().buffer_length
    );

    // Debug: Print serialized data info
    RCLCPP_DEBUG(this->get_logger(), "NavSatFix serialized: length=%zu", data.serialized_data.size());
    if (data.serialized_data.size() > 0) {
        std::string hex_dump;
        size_t dump_len = std::min(data.serialized_data.size(), size_t(64));
        for (size_t i = 0; i < dump_len; ++i) {
            char hex[4];
            snprintf(hex, sizeof(hex), "%02x ", data.serialized_data[i]);
            hex_dump += hex;
        }
        if (data.serialized_data.size() > 64) {
            hex_dump += "... (total " + std::to_string(data.serialized_data.size()) + " bytes)";
        }
        RCLCPP_DEBUG(this->get_logger(), "NavSatFix first 64 bytes: %s", hex_dump.c_str());
    }

    {
        std::lock_guard<std::mutex> lock(queue_mutex_);
        if (data_queue_.size() > 2) {
            data_queue_.pop();  // Drop oldest if queue is too long
        }
        data_queue_.push(std::move(data));
    }
    data_cond_var_.notify_one();
}

void ZmqClientNode::zmq_send_loop() {
    while (rclcpp::ok() && running_) {
        Data data;
        {
            std::unique_lock<std::mutex> lock(queue_mutex_);
            data_cond_var_.wait(lock, [this]() { return !data_queue_.empty() || !running_; });

            if (!running_) {
                break;
            }

            data = std::move(data_queue_.front());
            data_queue_.pop();
        }
        
        try {
            // ZMQ PUB/SUB: 토픽 이름을 먼저 보내고, 그 다음 데이터 (멀티파트 메시지)
            zmq::message_t topic_msg(data.topic_name.size());
            memcpy(topic_msg.data(), data.topic_name.data(), data.topic_name.size());
            socket_.send(topic_msg, zmq::send_flags::sndmore);  // sndmore: 더 보낼 메시지가 있음
            
            zmq::message_t data_msg(data.serialized_data.size());
            memcpy(data_msg.data(), data.serialized_data.data(), data.serialized_data.size());
            socket_.send(data_msg, zmq::send_flags::none);  // 마지막 메시지
            
            RCLCPP_DEBUG(this->get_logger(), "Sent ZMQ message: topic=%s, size=%zu", 
                        data.topic_name.c_str(), data.serialized_data.size());
        } catch (const zmq::error_t & e) {
            RCLCPP_ERROR(this->get_logger(), "ZMQ Send Error: %s", e.what());
        }
    }
}

}  // namespace zmq_client