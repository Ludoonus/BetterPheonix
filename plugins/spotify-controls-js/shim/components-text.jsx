// @components/Paragraph and @components/Span shims.
import React from "react";
export function Paragraph(props) {
    const { children, className, ...rest } = props;
    return <p className={className} {...rest}>{children}</p>;
}
export function Span(props) {
    const { children, className, ...rest } = props;
    return <span className={className} {...rest}>{children}</span>;
}