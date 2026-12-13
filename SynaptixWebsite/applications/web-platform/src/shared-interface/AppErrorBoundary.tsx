import React from 'react';
import { navigateTo, ROUTES } from '../configuration/navigation.js';

export interface AppErrorBoundaryProps {
  resetKey?: string;
  children: React.ReactNode;
}

interface AppErrorBoundaryState {
  hasError: boolean;
}

export class AppErrorBoundary extends React.Component<
  AppErrorBoundaryProps,
  AppErrorBoundaryState
> {
  public override state: AppErrorBoundaryState = { hasError: false };

  public static getDerivedStateFromError(): AppErrorBoundaryState {
    return { hasError: true };
  }

  public override componentDidCatch(error: Error, info: React.ErrorInfo): void {
    console.error('[AppErrorBoundary] Page render failed:', error, info.componentStack);
  }

  public override componentDidUpdate(prevProps: AppErrorBoundaryProps): void {
    if (this.state.hasError && prevProps.resetKey !== this.props.resetKey) {
      this.setState({ hasError: false });
    }
  }

  private reset = (): void => {
    this.setState({ hasError: false });
  };

  private returnHome = (): void => {
    navigateTo(ROUTES.home);
    this.setState({ hasError: false });
  };

  public override render(): React.ReactNode {
    if (!this.state.hasError) {
      return this.props.children;
    }

    return (
      <main id="contentPage" className="commerce-page pointer" tabIndex={-1}>
        <div className="page-topline">
          <span className="eyebrow">Reforged Faith Online</span>
        </div>
        <div className="page-intro">
          <h2>Something went wrong</h2>
          <p>This page failed to display. You can try again or return to the Ether stage.</p>
        </div>
        <div style={{ display: 'flex', gap: '12px' }}>
          <button type="button" className="cta" onClick={this.reset}>
            Try again
          </button>
          <button
            type="button"
            className="cta"
            style={{ borderColor: 'var(--rule)', color: 'var(--frost-200)' }}
            onClick={this.returnHome}
          >
            Return to Ether
          </button>
        </div>
      </main>
    );
  }
}