"""Public host-side tinySpec clients. Hardware dependencies are loaded on demand."""
from .common import TinySpecError, UnsupportedOperation
from .ble import BleClient
from .wifi import WifiClient
from .usb import UsbClient

__all__ = ['BleClient', 'WifiClient', 'UsbClient', 'TinySpecError', 'UnsupportedOperation']
