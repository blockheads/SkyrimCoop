"""Pure checks on recorded observations from the two games."""


class Missing(ValueError):
    """A required field is unreadable. Its absence cannot establish a gameplay result."""
