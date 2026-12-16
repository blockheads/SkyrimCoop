"""Discover each gameplay scenario once, in feature and filename order."""
from .scenarios import modules


def register_flows(registry):
    for module in modules():
        registry.discover(module)
