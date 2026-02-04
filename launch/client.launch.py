from launch import LaunchDescription
from launch_ros.actions import Node
from ament_index_python.packages import get_package_share_directory
import os


def generate_launch_description():
    package_dir = get_package_share_directory('zmq_client')
    param_file = os.path.join(package_dir, 'config', 'param.yaml')

    zmq_client_node = Node(
        package='zmq_client',
        executable='zmq_client_node',
        name='zmq_client_node',
        parameters=[param_file],
        output='screen'
    )

    return LaunchDescription([
        zmq_client_node
    ])
