#include <rclcpp/rclcpp.hpp>
#include "zmq_client/zmq_client_node.hpp"

int main(int argc, char ** argv)
{
    rclcpp::init(argc, argv);
    auto node = std::make_shared<zmq_client::ZmqClientNode>();
    rclcpp::spin(node);
    rclcpp::shutdown();
    return 0;
}