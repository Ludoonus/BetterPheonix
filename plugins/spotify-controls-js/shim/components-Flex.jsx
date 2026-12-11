// @components/Flex shim: minimal flex container with the same prop shape.
import React from "react";
export function Flex(props) {
    const { children, direction, justify, align, wrap, className, style, ...rest } = props;
    return (
        <div
            className={className}
            style={{
                display: "flex",
                flexDirection: direction,
                justifyContent: justify,
                alignItems: align,
                flexWrap: wrap,
                ...style,
            }}
            {...rest}
        >
            {children}
        </div>
    );
}