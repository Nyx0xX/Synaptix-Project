import React from 'react';
import { mergeClassNames } from '../utilities/classNames.js';

export interface DataTableColumn<T> {
  key: string;
  header: string;
  align?: 'left' | 'center' | 'right';
  width?: string;
  render: (row: T, rowIndex: number) => React.ReactNode;
}

export interface DataTableProps<T> {
  columns: readonly DataTableColumn<T>[];
  rows: readonly T[];
  getRowKey: (row: T, index: number) => string | number;
  emptyMessage?: string;
  onRowClick?: (row: T) => void;
  className?: string;
}

export function DataTable<T>({
  columns,
  rows,
  getRowKey,
  emptyMessage = 'No records available.',
  onRowClick,
  className,
}: DataTableProps<T>): React.ReactElement {
  return (
    <div
      className={mergeClassNames('w-full overflow-x-auto rounded-sm', className)}
      style={{
        border: '1px solid var(--rfo-border-hairline, rgba(207, 222, 239, 0.12))',
        backgroundColor: 'var(--rfo-bg-surface, #070c15)',
      }}
    >
      <table className="w-full border-collapse text-left text-sm">
        <thead>
          <tr
            style={{
              borderBottom: '1px solid var(--rfo-border-hairline, rgba(207, 222, 239, 0.12))',
              backgroundColor: 'var(--rfo-bg-elevated, #0b1220)',
            }}
          >
            {columns.map((column) => (
              <th
                key={column.key}
                className={mergeClassNames(
                  'px-4 py-3 text-[11px] font-medium uppercase tracking-[0.14em]',
                  column.align === 'right'
                    ? 'text-right'
                    : column.align === 'center'
                      ? 'text-center'
                      : 'text-left'
                )}
                style={{
                  width: column.width,
                  color: 'var(--rfo-text-muted, #7f93ab)',
                }}
              >
                {column.header}
              </th>
            ))}
          </tr>
        </thead>
        <tbody>
          {rows.length === 0 ? (
            <tr>
              <td
                colSpan={columns.length}
                className="px-4 py-8 text-center text-sm"
                style={{ color: 'var(--rfo-text-muted, #7f93ab)' }}
              >
                {emptyMessage}
              </td>
            </tr>
          ) : (
            rows.map((row, index) => (
              <tr
                key={getRowKey(row, index)}
                tabIndex={onRowClick ? 0 : undefined}
                onClick={onRowClick ? () => onRowClick(row) : undefined}
                onKeyDown={
                  onRowClick
                    ? (event) => {
                        if (event.key === 'Enter' || event.key === ' ') {
                          event.preventDefault();
                          onRowClick(row);
                        }
                      }
                    : undefined
                }
                className={mergeClassNames(
                  'transition-colors duration-100 motion-reduce:transition-none',
                  onRowClick
                    ? 'cursor-pointer hover:bg-white/[0.04] focus:outline-none focus-visible:bg-white/[0.06] focus-visible:ring-1 focus-visible:ring-inset focus-visible:ring-[var(--rfo-accent-gold,#d8b065)]'
                    : ''
                )}
                style={{
                  borderBottom: '1px solid var(--rfo-border-hairline, rgba(207, 222, 239, 0.14))',
                }}
              >
                {columns.map((column) => (
                  <td
                    key={column.key}
                    className={mergeClassNames(
                      'px-4 py-3 align-middle',
                      column.align === 'right'
                        ? 'text-right'
                        : column.align === 'center'
                          ? 'text-center'
                          : 'text-left'
                    )}
                    style={{ color: 'var(--rfo-text-secondary, #cfdeef)' }}
                  >
                    {column.render(row, index)}
                  </td>
                ))}
              </tr>
            ))
          )}
        </tbody>
      </table>
    </div>
  );
}
