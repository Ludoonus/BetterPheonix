// @components/ErrorBoundary shim: real React error boundary.
import React from "react";

export default class ErrorBoundary extends React.Component {
    constructor(props) {
        super(props);
        this.state = { error: null };
    }
    static getDerivedStateFromError(error) {
        return { error };
    }
    render() {
        if (this.state.error) {
            const fallback = this.props.fallback;
            return typeof fallback === "function" ? fallback() : fallback ?? null;
        }
        return this.props.children;
    }
}