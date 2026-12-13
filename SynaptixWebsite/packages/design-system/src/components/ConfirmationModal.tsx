import React from 'react';
import { HairlineButton } from './HairlineButton.js';
import { ModalDialog } from './ModalDialog.js';

export interface ConfirmationModalProps {
  open: boolean;
  onClose: () => void;
  onConfirm: () => void;
  title: string;
  message: string;
  confirmLabel?: string;
  cancelLabel?: string;
  destructive?: boolean;
  loading?: boolean;
}

export function ConfirmationModal({
  open,
  onClose,
  onConfirm,
  title,
  message,
  confirmLabel = 'Confirm',
  cancelLabel = 'Cancel',
  destructive = false,
  loading = false,
}: ConfirmationModalProps): React.ReactElement | null {
  return (
    <ModalDialog
      open={open}
      onClose={onClose}
      title={title}
      maxWidthClassName="max-w-md"
      footer={
        <>
          <HairlineButton variant="secondary" size="sm" onClick={onClose} disabled={loading}>
            {cancelLabel}
          </HairlineButton>
          <HairlineButton
            variant={destructive ? 'danger' : 'primary'}
            size="sm"
            onClick={onConfirm}
            loading={loading}
          >
            {confirmLabel}
          </HairlineButton>
        </>
      }
    >
      <p className="leading-relaxed">{message}</p>
    </ModalDialog>
  );
}
